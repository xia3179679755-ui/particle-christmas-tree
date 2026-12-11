# -*- coding: utf-8 -*-
"""把 docs/preview/*.jpg.b64 还原成图片。

展示图以 base64 文本入库（纯文本通道也能承载二进制），
README 引用的 .jpg 由本脚本生成。
"""
import base64
import glob
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.join(ROOT, 'docs', 'preview')

def main():
    files = sorted(glob.glob(os.path.join(DIR, '*.b64')))
    if not files:
        print('docs/preview/ 下没有 .b64 文件', file=sys.stderr)
        return 1
    for src in files:
        target = src[:-4]
        with open(src, encoding='utf-8') as f:
            body = [ln for ln in f.read().splitlines() if ln and not ln.startswith('#')]
        data = base64.b64decode(''.join(body))
        with open(target, 'wb') as f:
            f.write(data)
        print('还原', os.path.basename(target), len(data), 'bytes')
    return 0

if __name__ == '__main__':
    sys.exit(main())
