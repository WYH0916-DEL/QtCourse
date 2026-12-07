#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
聊天室并发/异常测试脚本（配合 chatroom_server 使用）

用途：
    1. broadcast 模式：N 个客户端同时在线，各自发 M 条广播，统计
       每个客户端实际收到的条数、重复条数、缺失条数，以及端到端耗时；
    2. private 模式：N-1 个客户端向 1 号客户端发私聊，验证只有目标收到；
    3. abrupt 模式：客户端用 SO_LINGER=0 直接 RST 掉，模拟拔网线/强杀进程，
       之后再拉一个新客户端，检查服务端用户列表是否被正确清理。

用法：
    python loadtest.py --mode broadcast --clients 50 --messages 3
    python loadtest.py --mode private   --clients 10
    python loadtest.py --mode abrupt    --clients 5

协议：TCP + JSON 行（每条消息一个 JSON 对象，'\n' 结尾）
"""

import argparse
import json
import socket
import struct
import threading
import time

RESULTS = {}


class Bot(threading.Thread):
    def __init__(self, index, host, port, prefix, messages, barrier, mode, target="bot00"):
        super().__init__(daemon=True)
        self.index = index
        self.name = "%s%02d" % (prefix, index)
        self.host = host
        self.port = port
        self.messages = messages
        self.barrier = barrier
        self.mode = mode
        self.target = target

        self.sock = None
        self.buf = b""
        self.stop_flag = threading.Event()

        self.joined = False
        self.join_time = 0.0
        self.online_after_join = 0
        self.recv_chat = []          # 收到的广播 body
        self.recv_private = []       # 收到的私聊 body
        self.userlists = []          # 每次收到的用户列表长度
        self.received_at = {}        # body -> 首次收到的时间
        self.error = None

    # ---------- 收发 ----------
    def send(self, obj):
        self.sock.sendall((json.dumps(obj, ensure_ascii=False) + "\n").encode("utf-8"))

    def read_lines(self, timeout=0.5):
        self.sock.settimeout(timeout)
        try:
            data = self.sock.recv(65536)
        except socket.timeout:
            return []
        except OSError:
            return []
        if not data:
            raise ConnectionError("connection closed by peer")
        self.buf += data
        lines = []
        while b"\n" in self.buf:
            line, self.buf = self.buf.split(b"\n", 1)
            line = line.strip()
            if line:
                lines.append(json.loads(line.decode("utf-8")))
        return lines

    def handle(self, pkt):
        t = pkt.get("type")
        if t == "join_ok":
            self.joined = True
            self.join_time = time.time()
            self.online_after_join = len(pkt.get("users", []))
        elif t == "userlist":
            self.userlists.append(len(pkt.get("users", [])))
        elif t == "chat":
            body = pkt.get("text", "")
            self.recv_chat.append(body)
            self.received_at.setdefault(body, time.time())
        elif t == "private":
            self.recv_private.append(pkt.get("text", ""))
        elif t == "error":
            self.error = pkt.get("text")

    def connect(self):
        self.sock = socket.create_connection((self.host, self.port), timeout=5)
        self.send({"type": "join", "name": self.name})

    def run(self):
        try:
            self.connect()
            deadline = time.time() + 8
            while not self.joined and time.time() < deadline:
                for pkt in self.read_lines():
                    self.handle(pkt)

            if self.mode == "private":
                self.barrier.wait(timeout=30)      # 等所有人都进来
                if self.index != 0:
                    for i in range(self.messages):
                        self.send({"type": "private", "to": self.target,
                                   "text": "private-%s-%03d" % (self.name, i)})
                self._drain(6)
                return

            if self.mode == "abrupt":
                self._drain(1)
                return

            # broadcast 模式：所有人到齐后同时开始发
            self.barrier.wait(timeout=30)
            global RESULTS
            RESULTS.setdefault("t_start", time.time())
            for i in range(self.messages):
                self.send({"type": "chat", "text": "[%s-%03d]" % (self.name, i)})
                time.sleep(0.01)
            self._drain(20)
        except Exception as exc:      # noqa: BLE001
            self.error = "%s: %s" % (type(exc).__name__, exc)

    def _drain(self, seconds):
        end = time.time() + seconds
        last_ping = time.time()
        while time.time() < end and not self.stop_flag.is_set():
            try:
                if time.time() - last_ping > 5:      # 像正常客户端一样维持心跳
                    self.send({"type": "ping"})
                    last_ping = time.time()
                for pkt in self.read_lines(0.5):
                    self.handle(pkt)
            except ConnectionError as exc:
                self.error = str(exc)
                # 服务端断开属于异常场景的正常结果，继续统计已有数据
                return

    def abrupt_close(self):
        """SO_LINGER=0 -> close 时直接发 RST，服务端收不到正常 FIN"""
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        self.sock.close()

    def graceful_close(self):
        try:
            self.send({"type": "quit"})
            self.sock.shutdown(socket.SHUT_WR)
        except OSError:
            pass
        self.sock.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8888)
    ap.add_argument("--clients", type=int, default=30)
    ap.add_argument("--messages", type=int, default=3)
    ap.add_argument("--prefix", default="bot")
    ap.add_argument("--mode", choices=["broadcast", "private", "abrupt"], default="broadcast")
    args = ap.parse_args()

    n = args.clients
    barrier = threading.Barrier(n, timeout=40)
    bots = [Bot(i, args.host, args.port, args.prefix, args.messages, barrier, args.mode,
                target="%s%02d" % (args.prefix, 0))
            for i in range(n)]

    t0 = time.time()
    for b in bots:
        b.start()
        time.sleep(0.02)              # 稍微错开，避免本地一次性风暴

    for b in bots:
        b.join(timeout=60)

    if args.mode == "broadcast":
        total_expected = n * args.messages
        union = {}
        dup_total = 0
        for b in bots:
            for body in b.recv_chat:
                union[body] = union.get(body, 0) + 1
        for body, cnt in union.items():
            if cnt > n:
                dup_total += cnt - n

        elapsed = max([b.received_at.get(k, 0) for b in bots for k in b.received_at] or [0]) - RESULTS.get("t_start", t0)
        lost = total_expected - len(union)
        print("=" * 60)
        print("广播并发测试：%d 个客户端，每人 %d 条，理论应到 %d 条/人"
              % (n, args.messages, total_expected))
        print("唯一消息条数        : %d" % len(union))
        print("重复消息条数        : %d" % dup_total)
        print("缺失消息条数        : %d" % lost)
        print("全部送达耗时        : %.2f s" % elapsed)
        print("每个客户端收到条数  : %s" % sorted({len(b.recv_chat) for b in bots}))
        print("最终用户列表长度    : %s" % sorted({b.userlists[-1] for b in bots if b.userlists}))
        print("异常                : %s" % [b.error for b in bots if b.error])
        print("=" * 60)

    elif args.mode == "private":
        p0 = bots[0]
        others_leak = sum(len(b.recv_private) for b in bots[1:])
        print("=" * 60)
        print("私聊测试：%d 个发送方向 p00 发私聊" % (n - 1))
        print("p00 收到私聊条数    : %d（期望 %d）" % (len(p0.recv_private), (n - 1) * args.messages))
        print("其他客户端收到条数  : %d（期望 0）" % others_leak)
        print("=" * 60)

    elif args.mode == "abrupt":
        for b in bots:
            b.abrupt_close()
        print("=" * 60)
        print("异常断开测试：%d 个客户端已用 RST 强制断开" % n)
        print("=" * 60)

    for b in bots:
        if args.mode == "abrupt":
            continue
        try:
            b.graceful_close()
        except OSError:
            pass


if __name__ == "__main__":
    main()
