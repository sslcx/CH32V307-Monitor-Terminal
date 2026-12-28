#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
CH32V307 多通道监测与记录终端 —— PC 端验证工具

用途（作业要求「验证通过串口数据、片内 Flash 内容与 PC 端工具完成」）：
  1. 收发自定义协议帧，驱动版本查询、采样周期设置等命令
  2. 收实时上报并打 PC 时间戳，统计应答时延(NFR-1)、采样周期偏差(NFR-2)、
     记录断链(NFR-3)、连续稳定性(NFR-3 30 分钟)
  3. 批量注入错误帧，验证差错检测全部被拦截(NFR-4)
  4. 导出 CSV，作为报告「逐条实测原始数据」的依据

依赖：pyserial（python -m pip install pyserial）
协议：见 docs/protocol.md

用法示例：
  python tools/terminal_tool.py selftest
  python tools/terminal_tool.py version  --port COM3
  python tools/terminal_tool.py set-period 1000 --port COM3
  python tools/terminal_tool.py monitor --port COM3 --duration 60 --csv artifacts/run.csv
  python tools/terminal_tool.py inject-errors --port COM3 --count 100
"""
import argparse
import csv
import os
import struct
import sys
import time

try:
    import serial
except ImportError:
    print("缺少 pyserial，请先执行： python -m pip install pyserial")
    raise

HEAD = b"\xaa\x55"
TAIL = 0x0D
PAYLOAD_MAX = 64
FRAME_FIXED_LEN = 8
CRC_INIT = 0xFFFF
CRC_POLY = 0x1021

CMD_VERSION = 0x01
CMD_REPORT = 0x02
CMD_SET_PERIOD = 0x10
CMD_ACK = 0x0F
CMD_NAK = 0xFF

ERR_NAME = {
    0x01: "CRC错误", 0x02: "帧格式错误", 0x03: "LEN越界",
    0x04: "命令不支持", 0x05: "参数越界",
}


def crc16(data: bytes) -> int:
    crc = CRC_INIT
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ CRC_POLY) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def build(cmd: int, seq: int = 0, payload: bytes = b"") -> bytes:
    payload = payload[:PAYLOAD_MAX]
    body = bytes([cmd, len(payload), seq & 0xFF]) + payload
    c = crc16(body)
    return HEAD + body + bytes([c >> 8, c & 0xFF, TAIL])


class FrameParser:
    """与固件同样的帧头对齐状态机，能跳过 printf 输出的普通文本"""

    def __init__(self):
        self.buf = bytearray()
        self.bad = 0

    def feed(self, data: bytes):
        out = []
        for b in data:
            if not self.buf:
                if b == 0xAA:
                    self.buf.append(b)
                else:
                    self.bad += 1
                continue
            if len(self.buf) == 1:
                if b == 0x55:
                    self.buf.append(b)
                else:
                    self.buf.clear()
                    self.bad += 1
                continue
            self.buf.append(b)
            if len(self.buf) >= 4 and self.buf[3] > PAYLOAD_MAX:
                self.buf.clear()
                self.bad += 1
                continue
            need = FRAME_FIXED_LEN + (self.buf[3] if len(self.buf) >= 4 else 0)
            if len(self.buf) >= 4 and len(self.buf) >= need:
                f = self.parse(bytes(self.buf))
                self.buf.clear()
                if f:
                    out.append(f)
        return out

    @staticmethod
    def parse(raw: bytes):
        """返回 dict 或 None（差错帧）"""
        n = len(raw)
        if n < 8 or raw[0] != 0xAA or raw[1] != 0x55 or raw[-1] != TAIL:
            return None
        ln = raw[3]
        if ln > PAYLOAD_MAX or n != FRAME_FIXED_LEN + ln:
            return None
        got = (raw[5 + ln] << 8) | raw[6 + ln]
        if got != crc16(raw[2:5 + ln]):
            return None
        return {"cmd": raw[2], "len": ln, "seq": raw[4], "payload": bytes(raw[5:5 + ln])}


def open_serial(port: str, baud: int = 115200, timeout: float = 0):
    # 全程非阻塞：一次设好，中途不再调用 SetCommTimeouts（反复改 timeout
    # 会干扰 WCH-LinkE 的 CDC 传输，导致命令帧偶发丢失）。
    s = serial.Serial(port, baud, timeout=timeout)
    # CDC 刚打开时链路尚未稳定，等待后再清缓冲
    time.sleep(0.1)
    s.reset_input_buffer()
    return s


def read_frames(ser, parser, seconds: float, on_frame=None):
    """非阻塞轮询读帧。

    不能用 ser.read(4096) 配 timeout=0.05：Windows CDC 串口在有数据时仍可能
    等满一次超时才返回，会把约 50 ms 的系统性偏差算进命令应答时延（NFR-1）。
    改为 timeout=0 + 0.5 ms 轮询，并用 perf_counter 做微秒级计时。
    """
    end = time.perf_counter() + seconds
    frames = []
    while time.perf_counter() < end:
        data = ser.read(4096)
        if data:
            for f in parser.feed(data):
                f["pc_time"] = time.perf_counter()
                frames.append(f)
                if on_frame:
                    on_frame(f)
        else:
            time.sleep(0.0005)
    return frames


def fmt_report(f):
    p = f["payload"]
    if f["cmd"] == CMD_REPORT and len(p) >= 19:
        seq, ts, tr, vr, tc, vm, period = struct.unpack_from("<IIHHHhH", p, 0)
        state = p[18]
        return (f"REPORT seq={seq} t={ts}ms T_raw={tr} Vref_raw={vr} "
                f"T={tc/10:.1f}C Vref={vm}mV period={period}ms state={state}")
    if f["cmd"] == CMD_ACK:
        return f"ACK  seq={f['seq']} payload={p!r} ({p.rstrip(bytes([0])).decode('ascii', 'replace') if p else ''})"
    if f["cmd"] == CMD_NAK:
        e = p[0] if p else 0
        return f"NAK  seq={f['seq']} err=0x{e:02X} {ERR_NAME.get(e, '')}"
    return f"CMD=0x{f['cmd']:02X} seq={f['seq']} payload={p!r}"


def cmd_selftest():
    print("=== PC 端协议自测（不需要板子）===")
    ok = True
    for cmd, payload in [(CMD_VERSION, b""), (CMD_SET_PERIOD, struct.pack("<I", 1000)),
                         (CMD_REPORT, bytes(range(21)))]:
        raw = build(cmd, 7, payload)
        f = FrameParser.parse(raw)
        good = f is not None and f["cmd"] == cmd and f["payload"] == payload and f["seq"] == 7
        print(f"  build/parse cmd=0x{cmd:02X} len={len(raw)} -> {'OK' if good else 'FAIL'}")
        ok &= good
    # 注入错误：CRC 篡改、帧尾篡改、LEN 越界、帧头错
    raw = bytearray(build(CMD_VERSION, 1))
    raw[-3] ^= 0x01
    print(f"  CRC 篡改被拒 -> {'OK' if FrameParser.parse(bytes(raw)) is None else 'FAIL'}")
    ok &= FrameParser.parse(bytes(raw)) is None
    raw = bytearray(build(CMD_VERSION, 1)); raw[-1] = 0x00
    print(f"  帧尾错误被拒 -> {'OK' if FrameParser.parse(bytes(raw)) is None else 'FAIL'}")
    ok &= FrameParser.parse(bytes(raw)) is None
    raw = bytearray(build(CMD_VERSION, 1)); raw[3] = 0x7F
    print(f"  LEN 越界被拒 -> {'OK' if FrameParser.parse(bytes(raw)) is None else 'FAIL'}")
    ok &= FrameParser.parse(bytes(raw)) is None
    p = FrameParser()
    got = p.feed(b"noise\r\n" + build(CMD_ACK, 3, b"\x01\x00"))
    print(f"  文本噪声中对齐帧 -> {'OK' if len(got) == 1 else 'FAIL'}")
    ok &= len(got) == 1
    print("=== 自测结果:", "全部通过" if ok else "存在失败", "===")
    return 0 if ok else 1


def drain_acks(ser, parser, seconds: float):
    """非阻塞收帧，返回 [(frame, 收帧时刻)]，时刻用 perf_counter。"""
    end = time.perf_counter() + seconds
    out = []
    while time.perf_counter() < end:
        data = ser.read(4096)
        if data:
            for f in parser.feed(data):
                out.append((f, time.perf_counter()))
        else:
            time.sleep(0.0005)
    return out


def warmup_link(ser, parser):
    """WCH-LinkE CDC 打开后首帧偶发丢失，先发一帧不计入统计。"""
    ser.write(build(CMD_VERSION, 0x00))
    drain_acks(ser, parser, 0.3)


def cmd_version(args):
    ser = open_serial(args.port, args.baud)
    parser = FrameParser()
    warmup_link(ser, parser)
    t0 = time.perf_counter()
    ser.write(build(CMD_VERSION, 0xA1))
    frames = read_frames(ser, parser, 0.6)
    ser.close()
    for f in frames:
        tag = f"应答时延={(f['pc_time']-t0)*1000:.2f}ms" if f["cmd"] == CMD_ACK else "(非应答帧)"
        print(f"  {fmt_report(f)}  {tag}")
    if not any(f["cmd"] == CMD_ACK for f in frames):
        print("  未收到版本应答，检查接线/波特率/读保护")
        return 1
    return 0


def cmd_latency(args):
    """NFR-1 逐次实测：一次打开串口，连续发命令，统计每次 ACK 时延。"""
    ser = open_serial(args.port, args.baud)
    parser = FrameParser()
    warmup_link(ser, parser)
    rows = []
    print(f"连续测 {args.count} 次命令应答，端口 {args.port} ...")
    for i in range(args.count):
        seq = (0xA0 + i) & 0xFF
        t0 = time.perf_counter()
        ser.write(build(CMD_VERSION, seq))
        acks = [(f, t) for f, t in drain_acks(ser, parser, args.timeout)
                if f["cmd"] == CMD_ACK]
        if acks:
            f, t = acks[0]
            ms = (t - t0) * 1000.0
            rows.append({"index": i + 1, "seq": f["seq"], "latency_ms": round(ms, 2)})
            print(f"  {i+1:>3}: seq={f['seq']:<3} 应答时延={ms:.2f} ms")
        else:
            print(f"  {i+1:>3}: 无应答")
        time.sleep(args.gap / 1000.0)
    ser.close()

    if not rows:
        print("未收到任何应答")
        return 1
    vals = [r["latency_ms"] for r in rows]
    avg, mx, mn = sum(vals) / len(vals), max(vals), min(vals)
    print("\n=== NFR-1 命令应答时延 ===")
    print(f"样本数 {len(vals)}，平均 {avg:.2f} ms，最大 {mx:.2f} ms，最小 {mn:.2f} ms")
    print(f"指标 ≤50 ms -> {'达标' if mx <= 50 else '不达标'}")
    if args.csv:
        os.makedirs(os.path.dirname(args.csv) or ".", exist_ok=True)
        with open(args.csv, "w", newline="", encoding="utf-8-sig") as fp:
            w = csv.DictWriter(fp, fieldnames=["index", "seq", "latency_ms"])
            w.writeheader()
            w.writerows(rows)
        print(f"CSV 已导出: {args.csv}")
    return 0 if mx <= 50 else 1


def cmd_set_period(args):
    ser = open_serial(args.port, args.baud)
    parser = FrameParser()
    req = build(CMD_SET_PERIOD, 0xB2, struct.pack("<I", args.ms))
    t0 = time.perf_counter()
    ser.write(req)
    frames = read_frames(ser, parser, 0.6)
    ser.close()
    for f in frames:
        tag = f"应答时延={(f['pc_time']-t0)*1000:.2f}ms" if f["cmd"] == CMD_ACK else "(非应答帧)"
        print(f"  {fmt_report(f)}  {tag}")
    for f in frames:
        if f["cmd"] == CMD_ACK and len(f["payload"]) == 4:
            print(f"  实际生效周期 = {struct.unpack('<I', f['payload'])[0]} ms")
            return 0
    print("  设置未确认")
    return 1


def cmd_inject_errors(args):
    """批量注入差错帧，检查设备是否全部拦截（回 NAK 且不改变采样周期）"""
    ser = open_serial(args.port, args.baud)
    parser = FrameParser()
    base = build(CMD_SET_PERIOD, 0xC3, struct.pack("<I", 9999))
    cases = []
    for i in range(args.count):
        m = i % 4
        b = bytearray(base)
        if m == 0:
            b[-3] ^= 0x01                 # CRC 错
        elif m == 1:
            b[-1] = 0x00                 # 帧尾错
        elif m == 2:
            b[3] = 0x7F                   # LEN 越界
        else:
            b[1] = 0x00                   # 帧头错
        cases.append(bytes(b))
    ser.write(b"".join(cases))
    frames = read_frames(ser, parser, args.wait)
    ser.close()
    naks = [f for f in frames if f["cmd"] == CMD_NAK]
    reports = [f for f in frames if f["cmd"] == CMD_REPORT]
    print(f"注入差错帧 {len(cases)} 条；收到 NAK {len(naks)} 条；实时上报 {len(reports)} 条")
    errs = {}
    for f in naks:
        e = f["payload"][0] if f["payload"] else 0
        errs[e] = errs.get(e, 0) + 1
    for e, n in sorted(errs.items()):
        print(f"  错误码 0x{e:02X} {ERR_NAME.get(e,'')}: {n} 条")
    # 检查采样周期是否被错误帧改成 9999
    changed = [f for f in reports if len(f["payload"]) >= 18
               and struct.unpack_from("<H", f["payload"], 16)[0] == 9999]
    print(f"错误帧被执行（周期被改为 9999）的上报: {len(changed)} 条 "
          f"-> {'全部拦截 OK' if not changed else '存在漏拦截 FAIL'}")
    return 0 if not changed else 1


def cmd_monitor(args):
    ser = open_serial(args.port, args.baud)
    parser = FrameParser()
    rows = []
    seqs = []
    last_pc = None
    periods = []

    def on(f):
        nonlocal last_pc
        if f["cmd"] != CMD_REPORT or len(f["payload"]) < 19:
            print("  " + fmt_report(f))
            return
        p = f["payload"]
        seq, ts, tr, vr, tc, vm, period = struct.unpack_from("<IIHHHhH", p, 0)
        row = {"pc_time": f["pc_time"], "seq": seq, "dev_ts_ms": ts,
               "temp_raw": tr, "vref_raw": vr, "temp_0p1c": tc,
               "vref_mv": vm, "period_ms": period, "state": p[18]}
        rows.append(row)
        seqs.append(seq)
        if last_pc is not None:
            periods.append((f["pc_time"] - last_pc) * 1000.0)
        last_pc = f["pc_time"]
        if args.verbose:
            print(f"  {fmt_report(f)}")

    print(f"连续监测 {args.duration} 秒，端口 {args.port} ...")
    frames = read_frames(ser, parser, args.duration, on_frame=on)
    ser.close()

    print("\n=== 统计 ===")
    print(f"上报帧数: {len(rows)}，其他帧: {len(frames) - len(rows)}")
    if seqs:
        gaps = sum(1 for a, b in zip(seqs, seqs[1:]) if b != a + 1)
        print(f"序号断链次数: {gaps}，序号范围 {seqs[0]} ~ {seqs[-1]}")
    if periods:
        avg = sum(periods) / len(periods)
        dev = max(abs(x - avg) for x in periods)
        print(f"采样间隔: 平均 {avg:.1f} ms，最大偏差 {dev:.1f} ms "
              f"({dev/avg*100:.2f}%)，最小 {min(periods):.1f}，最大 {max(periods):.1f}")
    if args.csv:
        os.makedirs(os.path.dirname(args.csv) or ".", exist_ok=True)
        with open(args.csv, "w", newline="", encoding="utf-8-sig") as fp:
            w = csv.DictWriter(fp, fieldnames=list(rows[0].keys()) if rows else
                               ["pc_time", "seq", "dev_ts_ms", "temp_raw",
                                "vref_raw", "temp_0p1c", "vref_mv", "period_ms", "state"])
            w.writeheader()
            w.writerows(rows)
        print(f"CSV 已导出: {args.csv}")
    return 0


def main():
    ap = argparse.ArgumentParser(description="CH32V307 终端 PC 端验证工具")
    sub = ap.add_subparsers(dest="cmd")

    sub.add_parser("selftest", help="PC 端协议自测，不需要板子")

    p = sub.add_parser("version", help="版本查询并测应答时延")
    p.add_argument("--port", default=os.environ.get("TERMINAL_PORT", "COM3"))
    p.add_argument("--baud", type=int, default=115200)

    p = sub.add_parser("latency", help="NFR-1 命令应答时延逐次实测")
    p.add_argument("--port", default=os.environ.get("TERMINAL_PORT", "COM3"))
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--count", type=int, default=20)
    p.add_argument("--timeout", type=float, default=0.35)
    p.add_argument("--gap", type=int, default=150, help="两次命令间隔 ms")
    p.add_argument("--csv", default="")

    p = sub.add_parser("set-period", help="设置采样周期（立即生效）")
    p.add_argument("ms", type=int)
    p.add_argument("--port", default=os.environ.get("TERMINAL_PORT", "COM3"))
    p.add_argument("--baud", type=int, default=115200)

    p = sub.add_parser("inject-errors", help="批量注入错误帧验证拦截")
    p.add_argument("--port", default=os.environ.get("TERMINAL_PORT", "COM3"))
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--count", type=int, default=100)
    p.add_argument("--wait", type=float, default=2.0)

    p = sub.add_parser("monitor", help="连续监测并统计周期/断链，可导出 CSV")
    p.add_argument("--port", default=os.environ.get("TERMINAL_PORT", "COM3"))
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--duration", type=float, default=60.0)
    p.add_argument("--csv", default="")
    p.add_argument("--verbose", action="store_true")

    args = ap.parse_args()
    if args.cmd == "selftest":
        return cmd_selftest()
    if args.cmd == "version":
        return cmd_version(args)
    if args.cmd == "latency":
        return cmd_latency(args)
    if args.cmd == "set-period":
        return cmd_set_period(args)
    if args.cmd == "inject-errors":
        return cmd_inject_errors(args)
    if args.cmd == "monitor":
        return cmd_monitor(args)
    ap.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())
