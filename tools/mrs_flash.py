#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""WCH-Link 私有通道烧录工具（不依赖 MounRiver Studio 界面）。

背景：芯片开启读保护时，OpenOCD 的 flash write_image / program 会被
"Read-Protect Status Currently Enabled" 拒绝，且 flash protect off 只改了
选项字节、刷新不了 WCH-Link 固件内部的状态缓存。MRS 自身下载走的是
McuCompilerDll.dll 的 MRSFunc_FlashOperationExB，能在一次操作里完成
「解除代码保护 + 全擦 + 编程 + 校验 + 复位运行」，故这里直接复用该 DLL。

依赖：MounRiver Studio 3（提供 McuCompilerDll.dll）、Python 3（仅标准库 ctypes）。
用法：
    python tools/mrs_flash.py --hex <xxx.hex>
    python tools/mrs_flash.py --status          仅查询读保护状态
    python tools/mrs_flash.py --hex <xxx.hex> --flags 47
"""

import argparse
import ctypes
import os
import sys
import time

DEFAULT_MRS = r"D:/yingyong/MRS/MounRiver_Studio3"
DEFAULT_ADDR = 0x08000000

# FlashOperationExB 的操作位掩码（与 MRS 下载配置一致）
FLAG_POWER_OFF   = 128   # 关闭 WCH-Link 电源输出
FLAG_CLEAR_FLASH = 64    # 断电清 CodeFlash
FLAG_UNPROTECT   = 32    # 关闭 MCU 代码保护
FLAG_SDI_PRINTF  = 16
FLAG_ERASE       = 8
FLAG_PROGRAM     = 4
FLAG_VERIFY      = 2
FLAG_RESET       = 1
DEFAULT_FLAGS = FLAG_UNPROTECT | FLAG_ERASE | FLAG_PROGRAM | FLAG_VERIFY | FLAG_RESET  # 47

# clkSpeed: High=1, Middle=2, Low=3（MRS 下载配置中的 CLK 速度）
CLK_LOW = 3

# QueryRProtect 返回值：3=保护开启，4=保护已解除
RPT_ENABLED = 3
RPT_DISABLED = 4


def load_lib(mrs_root):
    cl = os.path.join(mrs_root, "resources", "app", "resources", "win32",
                      "components", "WCH", "Others", "CommunicationLib", "default")
    dll = os.path.join(cl, "McuCompilerDll.dll")
    if not os.path.isfile(dll):
        raise FileNotFoundError("找不到 %s，用 --mrs-root 指定 MounRiver Studio 3 安装目录" % dll)
    os.environ["PATH"] = cl + os.pathsep + os.environ.get("PATH", "")
    os.add_dll_directory(cl)
    lib = ctypes.WinDLL(dll)

    def fn(name, argtypes=()):
        f = getattr(lib, name)
        f.restype = ctypes.c_int
        f.argtypes = list(argtypes)
        return f

    return {
        "open":      fn("McuCompiler_OpenDevice"),
        "close":     fn("McuCompiler_CloseDevice"),
        "version":   fn("McuCompiler_GetDeviceVersion", [ctypes.POINTER(ctypes.c_int)] * 2),
        "set_chip":  fn("McuCompiler_SetTargetChip", [ctypes.c_int, ctypes.c_int]),
        "chip_id":   fn("MRSFunc_GetLinkedMCUID"),
        "query_rpt": fn("MRSFunc_QueryRProtect", [ctypes.c_int, ctypes.c_int]),
        "flash":     fn("MRSFunc_FlashOperationExB",
                        [ctypes.c_int, ctypes.c_int, ctypes.c_int,
                         ctypes.c_int, ctypes.c_char_p]),
    }


def main():
    ap = argparse.ArgumentParser(description="WCH-Link 私有通道烧录 CH32V307")
    ap.add_argument("--hex", help="待烧录的 Intel HEX 文件（默认取 firmware/zuoye/obj/terminal.hex）")
    ap.add_argument("--mrs-root", default=os.environ.get("MRS_ROOT", DEFAULT_MRS))
    ap.add_argument("--flags", type=int, default=DEFAULT_FLAGS, help="操作位掩码，默认 47")
    ap.add_argument("--address", type=lambda x: int(x, 0), default=DEFAULT_ADDR)
    ap.add_argument("--clk", type=int, default=CLK_LOW, choices=[1, 2, 3])
    ap.add_argument("--interface", type=int, default=0, choices=[0, 1],
                     help="调试接口模式：0=1-wire, 1=2-wires")
    ap.add_argument("--status", action="store_true", help="只查询读保护状态，不烧录")
    args = ap.parse_args()

    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(here)
    hex_path = args.hex or os.path.join(root, "firmware", "zuoye", "obj", "terminal.hex")

    f = load_lib(args.mrs_root)
    r = f["open"]()
    print("OpenDevice -> %d" % r)
    if r != 0:
        print("打开 WCH-Link 失败，检查连接与驱动")
        return 1
    try:
        maj, minr = ctypes.c_int(0), ctypes.c_int(0)
        ver = f["version"](ctypes.byref(maj), ctypes.byref(minr))
        uid = f["chip_id"]()
        print("GetDeviceVersion -> %d (major=%d, minor=%d)" % (ver, maj.value, minr.value))
        print("GetLinkedMCUID   -> %d" % uid)
        if uid == 0:
            print("未读到芯片 ID，检查 WCH-Link 与目标板连接")
            return 1
        state = f["query_rpt"](uid, args.clk)
        print("QueryRProtect    -> %d (%s)" %
              (state, "保护已解除" if state == RPT_DISABLED else
               "保护开启" if state == RPT_ENABLED else "未知状态"))
        if args.status:
            return 0

        if not os.path.isfile(hex_path):
            print("找不到固件：%s" % hex_path)
            return 1
        # MRS 内部用 '/' 风格路径，Windows 反斜杠会导致 DLL 解析失败
        hex_arg = hex_path.replace("\\", "/").encode("utf-8")
        r = f["set_chip"](uid, args.interface)
        print("SetTargetChip    -> %d" % r)
        print("FlashOperationExB(uid=%d, clk=%d, flags=%d, addr=0x%08X) ..." %
              (uid, args.clk, args.flags, args.address))
        # WCH-LinkE 偶发返回 103/104（芯片正在跑固件、刚被调试器挂起后状态未刷新），
        # 重试即可，属于链路瞬态而非固件问题。NFR-7 第三方复现时避免误判为失败。
        for attempt in range(1, 6):
            r = f["flash"](uid, args.clk, args.flags, args.address, hex_arg)
            if r == 0:
                break
            print("  第 %d 次下载返回 %d，重试 ..." % (attempt, r))
            time.sleep(0.3)
        print("FlashOperationExB -> %d (%s)" % (r, "成功" if r == 0 else "失败"))
        return 0 if r == 0 else 1
    finally:
        print("CloseDevice -> %d" % f["close"]())


if __name__ == "__main__":
    sys.exit(main())
