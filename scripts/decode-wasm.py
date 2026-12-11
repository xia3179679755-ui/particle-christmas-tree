# -*- coding: utf-8 -*-
"""把 vendor/*.b64 还原成二进制 wasm。

仓库用 base64 文本分发预编译内核（纯文本通道也能承载），
本地开发时跑这个脚本还原，或用 build-kernel.sh 重新编译。
"""
import base64
import glob
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VENDOR = os.path.join(ROOT, 'vendor')

def main():
    files = sorted(glob.glob(os.path.join(VENDOR, '*.wasm.b64')))
    if not files:
        print('vendor/ 下没有 .wasm.b64 文件', file=sys.stderr)
        return 1

    for src in files:
        target = src[:-4]  # 去掉 .b64
        with open(src, encoding='utf-8') as f:
            body = [ln for ln in f.read().splitlines() if ln and not ln.startswith('#')]
        data = base64.b64decode(''.join(body))
        with open(target, 'wb') as f:
            f.write(data)
        print('还原', os.path.basename(target), len(data), 'bytes')

    return 0

if __name__ == '__main__':
    sys.exit(main())
