#!/usr/bin/env python3
"""
haptic_control.py — ESP32 触觉反馈实时控制脚本 (4-motor)

使用 UDP 与 ESP32 通信, 支持交互式命令行控制.

用法:
    python haptic_control.py [--ip 192.168.137.100] [--port 5005]

命令:
    amp <motor|all> <duty>          设置振幅 (motor=1-4|all, duty=0-100)
    pattern <motor|all> <id>        播放预设模式 (id=0-11, 原始振幅)
    haptic <motor|all> <id> <amp>   f(amp,mode) 缩放播放 (id=0-11, amp=0-100)
    freq <hz>                       设置驱动频率 (10-1000 Hz)
    sweep [start] [end] [step]      扫频找谐振点
    stop <motor|all>                停止电机
    ping                            心跳检测
    list                            列出预设模式
    help                            显示帮助
    quit / q                        退出
"""

import socket
import argparse
import time

# ---- 默认配置 ----
DEFAULT_IP   = "192.168.137.180"
DEFAULT_PORT = 5005
TIMEOUT_S    = 2.0

# ---- 预设模式名称 ----
PATTERNS = {
    0:  "CLICK        — 短促单击 (30ms)",
    1:  "DOUBLE_CLICK — 双击 (30+50+30ms)",
    2:  "BUZZ         — 持续振动 (500ms)",
    3:  "RAMP_UP      — 渐强 (300ms)",
    4:  "RAMP_DOWN    — 渐弱 (300ms)",
    5:  "HEARTBEAT    — 心跳节奏",
    6:  "SOS          — 莫尔斯电码SOS",
    7:  "SINE_WAVE    — 正弦振幅调制 (1s)",
    8:  "TICK         — 极短滴答 (10ms)",
    9:  "ALERT        — 紧急4连击",
    10: "CONFIRM      — 操作确认 渐强+渐弱 (320ms)",
    11: "LONG_BUZZ    — 长振动 (1s 满幅)",
}


def send_cmd(sock: socket.socket, addr: tuple, cmd: str) -> str:
    """发送 UDP 命令并等待响应."""
    sock.sendto(cmd.encode(), addr)
    try:
        data, _ = sock.recvfrom(256)
        return data.decode()
    except socket.timeout:
        return "(timeout)"


def print_help():
    print("""
命令:
  amp <motor|all> <duty>        设置振幅 (motor=1-4|all, duty=0-100)
  pattern <motor|all> <id>      播放预设模式 (id=0-11, 原始振幅)
  haptic <motor|all> <id> <amp> f(amp,mode) 缩放播放 (id=0-11, amp=0-100)
  freq <hz>                     设置驱动频率 (10-1000 Hz)
  sweep [start] [end] [step] [hold_s]
                                扫频 (默认: 50-300 Hz, 步进10, 每频率停留1s)
  stop <motor|all>              停止电机
  ping                          心跳检测
  list                          列出预设模式
  help                          帮助
  quit / q                      退出

快捷键:
  1-9  电机1播放预设模式 0-8 (CLICK~TICK)
  0    全部停止
""")


def main():
    parser = argparse.ArgumentParser(description="ESP32 触觉反馈控制器")
    parser.add_argument("--ip", default=DEFAULT_IP, help=f"ESP32 IP (default: {DEFAULT_IP})")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help=f"UDP port (default: {DEFAULT_PORT})")
    args = parser.parse_args()

    addr = (args.ip, args.port)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(TIMEOUT_S)

    print(f"Haptic Controller — target {args.ip}:{args.port}")
    print("Type 'help' for commands, 'quit' to exit.\n")

    # 启动时发送 PING
    resp = send_cmd(sock, addr, "PING")
    if resp == "PONG":
        print(f"ESP32 online: {resp}")
    else:
        print(f"Warning: PING response = {resp} (device may be offline)")

    while True:
        try:
            line = input("haptic> ").strip()
        except (EOFError, KeyboardInterrupt):
            print("\nBye!")
            break

        if not line:
            continue

        # ---- 快捷键: 数字 0-8 ----
        if line in "012345678" and len(line) == 1:
            n = int(line)
            if n == 0:
                cmd = "STOP,ALL"
            else:
                cmd = f"PATTERN,1,{n - 1}"
            resp = send_cmd(sock, addr, cmd)
            print(f"  → {cmd}  ← {resp}")
            continue

        parts = line.lower().split()
        cmd_name = parts[0]

        if cmd_name in ("quit", "q", "exit"):
            print("Bye!")
            break

        elif cmd_name == "help":
            print_help()

        elif cmd_name == "list":
            print("预设模式:")
            for pid, name in PATTERNS.items():
                print(f"  {pid}: {name}")

        elif cmd_name == "ping":
            resp = send_cmd(sock, addr, "PING")
            print(f"  ← {resp}")

        elif cmd_name == "amp" and len(parts) == 3:
            motor = parts[1].upper()   # 1-4 or ALL
            duty  = parts[2]
            cmd = f"AMP,{motor},{duty}"
            resp = send_cmd(sock, addr, cmd)
            print(f"  ← {resp}")

        elif cmd_name == "pattern" and len(parts) == 3:
            motor = parts[1].upper()   # 1-4 or ALL
            pid   = parts[2]
            cmd = f"PATTERN,{motor},{pid}"
            resp = send_cmd(sock, addr, cmd)
            print(f"  ← {resp}")

        elif cmd_name == "haptic" and len(parts) == 4:
            motor = parts[1].upper()   # 1-4 or ALL
            pid   = parts[2]
            amp   = parts[3]
            cmd = f"HAPTIC,{motor},{pid},{amp}"
            resp = send_cmd(sock, addr, cmd)
            print(f"  ← {resp}")

        elif cmd_name == "freq" and len(parts) == 2:
            hz = parts[1]
            cmd = f"FREQ,{hz}"
            resp = send_cmd(sock, addr, cmd)
            print(f"  ← {resp}")

        elif cmd_name == "sweep":
            # sweep [start] [end] [step] [hold_s]
            start = int(parts[1]) if len(parts) > 1 else 50
            end   = int(parts[2]) if len(parts) > 2 else 300
            step  = int(parts[3]) if len(parts) > 3 else 10
            hold  = float(parts[4]) if len(parts) > 4 else 1.0

            # 先确保 motor 0 全振幅
            send_cmd(sock, addr, "AMP,1,100")
            print(f"  扫频: {start} → {end} Hz, 步进 {step}, 停留 {hold}s")
            print("  按 Ctrl+C 停止扫频")
            try:
                f = start
                while f <= end:
                    cmd = f"FREQ,{f}"
                    resp = send_cmd(sock, addr, cmd)
                    print(f"  {f:4d} Hz  ← {resp}")
                    time.sleep(hold)
                    f += step
            except KeyboardInterrupt:
                print("\n  扫频已停止")
            # 恢复 160Hz
            send_cmd(sock, addr, "FREQ,160")
            print("  已恢复 160 Hz")

        elif cmd_name == "stop":
            if len(parts) >= 2 and parts[1] == "all":
                cmd = "STOP,ALL"
            elif len(parts) == 2:
                cmd = f"STOP,{parts[1]}"
            else:
                print("Usage: stop <motor|all>")
                continue
            resp = send_cmd(sock, addr, cmd)
            print(f"  ← {resp}")

        else:
            # 尝试直接发送原始命令
            cmd = line.upper()
            resp = send_cmd(sock, addr, cmd)
            print(f"  → {cmd}  ← {resp}")

    sock.close()


if __name__ == "__main__":
    main()
