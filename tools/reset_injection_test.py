#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""NFR-4 复位/断电注入测试：反复在随机时刻复位芯片，核对参数与已确认记录。

作业要求「随机时刻复位/断电不少于 20 次：已确认写入的记录不损坏，参数配置
不丢失」。这里用调试器软复位注入（等效随机复位，无需人工拔插），每次：
  复位前读运行参数与当前记录序号 -> 复位 -> 复位后读回参数并分页读历史
  -> 判定「参数一致 / 历史记录可读且 CRC 有效 / 序号不回退」。

用法： python tools/reset_injection_test.py --count 20 --csv artifacts/nfr4_reset.csv
依赖： pyserial、MounRiver Studio 自带 OpenOCD（路径可用 --openocd 覆盖）
"""
import argparse
import csv
import os
import random
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import terminal_tool as T

DEFAULT_OCD = ("D:/yingyong/MRS/MounRiver_Studio3/resources/app/resources/win32/"
               "components/WCH/OpenOCD/OpenOCD/bin")


def reset_chip(ocd_dir):
    subprocess.run([os.path.join(ocd_dir, "openocd.exe"), "-f", "wch-riscv.cfg",
                    "-c", "init; reset run; shutdown"],
                   cwd=ocd_dir, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, timeout=40)


def query(ser, parser, cmd, payload=b"", wait=0.6):
    ser.write(T.build(cmd, 0x70, payload))
    return T.read_frames(ser, parser, wait)


def read_status(ser, parser):
    """0x15 状态查询：拿到 Flash 中真实的记录序号（复位后从最大有效序号续写）"""
    for f in query(ser, parser, T.CMD_GET_STATUS):
        if f["cmd"] == T.CMD_ACK and len(f["payload"]) >= 22:
            p = f["payload"]
            import struct
            return {"next_seq": struct.unpack_from("<I", p, 0)[0],
                    "count": struct.unpack_from("<I", p, 4)[0],
                    "param_seq": struct.unpack_from("<I", p, 8)[0],
                    "page": p[12], "state": p[13]}
    return None


def read_param(ser, parser):
    for f in query(ser, parser, T.CMD_GET_PARAM):
        if f["cmd"] == T.CMD_ACK and len(f["payload"]) == 32:
            return f["payload"]
    return None


def read_last_seq(ser, parser, wait=1.4):
    """从实时上报帧取当前采样/记录序号"""
    seq = None
    for f in T.read_frames(ser, parser, wait):
        if f["cmd"] == T.CMD_REPORT and len(f["payload"]) >= 4:
            import struct
            seq = struct.unpack_from("<I", f["payload"], 0)[0]
    return seq


def read_history(ser, parser, start, count=7):
    """从 start 起请求一页，返回记录列表（固件只返回 CRC 校验通过的记录）"""
    frames = query(ser, parser, T.CMD_READ_HIST,
                   start.to_bytes(4, "little") + bytes([count]), 0.6)
    out = []
    for f in frames:
        if f["cmd"] == T.CMD_HIST_PAGE and len(f["payload"]) >= 5:
            p = f["payload"]
            for k in range(p[4]):
                off = T.HIST_RSP_PREFIX + k * T.RECORD_SIZE
                if off + T.RECORD_SIZE <= len(p):
                    out.append(T.parse_record(p[off:off + T.RECORD_SIZE]))
    return out


def main():
    ap = argparse.ArgumentParser(description="NFR-4 复位注入测试")
    ap.add_argument("--port", default=os.environ.get("TERMINAL_PORT", "COM3"))
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--count", type=int, default=20)
    ap.add_argument("--openocd", default=DEFAULT_OCD)
    ap.add_argument("--csv", default="")
    args = ap.parse_args()

    rows = []
    print(f"复位注入测试 {args.count} 次，端口 {args.port} ...")
    for i in range(1, args.count + 1):
        # 随机等待，使复位落在采样周期内的随机时刻
        time.sleep(random.uniform(0.1, 1.0))
        ser = T.open_serial(args.port, args.baud)
        parser = T.FrameParser()
        T.warmup_link(ser, parser)

        before_param = read_param(ser, parser)
        before = read_status(ser, parser)
        ser.close()

        if before_param is None or before is None or before["next_seq"] <= 1:
            print(f"  {i:>2}: 复位前读数失败，跳过")
            continue
        last_seq = before["next_seq"] - 1   # 复位前最后一条已确认记录

        reset_chip(args.openocd)
        time.sleep(2.4)   # 等固件启动并完成若干次采样

        ser = T.open_serial(args.port, args.baud)
        parser = T.FrameParser()
        T.warmup_link(ser, parser)
        after_param = read_param(ser, parser)
        after = read_status(ser, parser)
        # 复位前最后一条「已确认写入」的记录，复位后必须仍能完整读出
        start = max(1, last_seq - 2)
        recs = read_history(ser, parser, start, 7)
        ser.close()

        param_ok = after_param is not None and after_param == before_param
        rec_ok = len(recs) >= 3 and any(r["seq"] == last_seq for r in recs)
        seq_ok = after is not None and after["next_seq"] >= before["next_seq"]
        ok = param_ok and rec_ok and seq_ok
        row = {"index": i, "before_next_seq": before["next_seq"],
               "last_record_seq": last_seq,
               "after_next_seq": after["next_seq"] if after else -1,
               "param_same": int(param_ok), "history_records": len(recs),
               "last_record_intact": int(rec_ok),
               "seq_not_rollback": int(seq_ok), "pass": int(ok)}
        rows.append(row)
        print(f"  {i:>2}: 末条记录 {last_seq:>4}, 序号 {before['next_seq']:>4}->{row['after_next_seq']:>4}, "
              f"历史可读{len(recs):>2}条, 末条完好={rec_ok}, 参数一致={param_ok} "
              f"-> {'通过' if ok else '失败'}")

    if not rows:
        print("无有效样本")
        return 1
    passed = sum(r["pass"] for r in rows)
    print(f"\n=== NFR-4 复位注入 ===")
    print(f"注入次数 {len(rows)}，通过 {passed}，失败 {len(rows)-passed}")
    print(f"指标：已确认记录不损坏、参数配置不丢失 -> {'达标' if passed == len(rows) else '不达标'}")
    if args.csv:
        os.makedirs(os.path.dirname(args.csv) or ".", exist_ok=True)
        with open(args.csv, "w", newline="", encoding="utf-8-sig") as fp:
            w = csv.DictWriter(fp, fieldnames=list(rows[0].keys()))
            w.writeheader()
            w.writerows(rows)
        print(f"CSV 已导出: {args.csv}")
    return 0 if passed == len(rows) else 1


if __name__ == "__main__":
    sys.exit(main())
