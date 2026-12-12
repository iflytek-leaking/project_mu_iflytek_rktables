#!/usr/bin/env python3
"""
mkbootimg_min.py — 最小 Android boot image 打包器（header v2）

用途：把 UEFI FV（BL33_AP_UEFI.Fv）包装成 recovery 分区可直接 dd 的
Android boot image（vendor U-Boot 的 rec 启动链只认 "ANDROID!" magic + AVB）。
raw FIT 塞 rec 过不了格式检查（见 common/android_bootloader.c）。

kernel_addr 必须与 FV 链接基址一致（0x00400000）——
vendor U-Boot android_image_get_kernel_addr() 非默认值时原样采用。

用法: mkbootimg_min.py --kernel <FV> --kernel_addr 0x00400000 -o rec.img
"""
import argparse, struct, sys

PAGE = 2048

def pad(b, size):
    return b + b"\x00" * ((size - len(b) % size) % size)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", required=True)
    ap.add_argument("--kernel_addr", required=True)
    ap.add_argument("--page_size", type=lambda x: int(x, 0), default=2048)
    ap.add_argument("--name", default="mu-rk3588")
    ap.add_argument("-o", "--output", required=True)
    a = ap.parse_args()

    kernel = open(a.kernel, "rb").read()
    kaddr = int(a.kernel_addr, 0)

    hdr = bytearray()
    hdr += b"ANDROID!"
    hdr += struct.pack("<I", len(kernel))        # kernel_size
    hdr += struct.pack("<I", kaddr)              # kernel_addr
    hdr += struct.pack("<I", 0)                  # ramdisk_size
    hdr += struct.pack("<I", 0)                  # ramdisk_addr
    hdr += struct.pack("<I", 0)                  # second_size
    hdr += struct.pack("<I", 0)                  # second_addr
    hdr += struct.pack("<I", kaddr + 0x100)      # tags_addr（无实际使用）
    hdr += struct.pack("<I", a.page_size)        # page_size
    hdr += struct.pack("<I", 2)                  # header_version = 2
    hdr += struct.pack("<I", 0)                  # os_version
    hdr += a.name.encode()[:16].ljust(16, b"\x00")   # name[16]
    hdr += b"\x00" * 512                              # cmdline[512]
    hdr += b"\x00" * 32                               # id[8]
    hdr += b"\x00" * 1024                             # extra_cmdline[1024]
    # v1/v2 扩展字段
    hdr += struct.pack("<I", 0)                  # recovery_dtbo_size
    hdr += struct.pack("<Q", 0)                  # recovery_dtbo_offset
    hdr += struct.pack("<I", len(hdr) + 16)      # header_size（v2 结构总长 1660，含自身）
    hdr += struct.pack("<I", 0)                  # dtb_size
    hdr += struct.pack("<Q", 0)                  # dtb_addr

    out = pad(bytes(hdr), a.page_size) + pad(kernel, a.page_size)
    open(a.output, "wb").write(out)
    print("rec image: %s (%d bytes, kernel_addr=0x%x)" % (a.output, len(out), kaddr))

if __name__ == "__main__":
    main()