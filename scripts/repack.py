#!/usr/bin/env python3
"""把 web 资源替换进基础 APK，并可选删除不需要的条目。

用法：
    python scripts/repack.py --base path/to/base.apk \
                             --stage path/to/stage \
                             --out build/unsigned.apk

stage 目录结构与 APK 内部路径一致：
    stage/assets/public/index.html  ->  APK 里的 assets/public/index.html
同名条目会被覆盖，stage 里独有的条目会被追加。

本工具只做「替换 web 资源」这一步；对齐与签名请用 Android build-tools：
    zipalign -f -p 4 unsigned.apk aligned.apk
    apksigner sign --ks release.jks --out signed.apk aligned.apk
"""
import argparse
import os
import sys
import zipfile

# 旧签名三件套，重签前必须移除
SIGNATURE_ENTRIES = {
    'META-INF/MANIFEST.MF',
}

def is_signature_block(name):
    if name in SIGNATURE_ENTRIES:
        return True
    upper = name.upper()
    return upper.startswith('META-INF/') and (
        upper.endswith('.RSA') or upper.endswith('.SF') or upper.endswith('.DSA')
    )

def collect_stage(stage_dir):
    overrides = {}
    for root, _dirs, files in os.walk(stage_dir):
        for name in files:
            full = os.path.join(root, name)
            arc = os.path.relpath(full, stage_dir).replace(os.sep, '/')
            overrides[arc] = full
    return overrides

def main():
    ap = argparse.ArgumentParser(description='把 web 资源替换进基础 APK')
    ap.add_argument('--base', required=True, help='基础 APK')
    ap.add_argument('--stage', required=True, help='覆盖源目录，结构与 APK 内部一致')
    ap.add_argument('--out', required=True, help='输出 APK')
    ap.add_argument('--drop', action='append', default=[],
                    help='额外要删除的 APK 内路径，可重复指定')
    args = ap.parse_args()

    if not os.path.isfile(args.base):
        sys.exit('基础 APK 不存在: ' + args.base)
    if not os.path.isdir(args.stage):
        sys.exit('stage 目录不存在: ' + args.stage)

    overrides = collect_stage(args.stage)
    extra_drop = set(args.drop)

    with zipfile.ZipFile(args.base) as zin:
        existing = set(zin.namelist())
        dropped = 0
        replaced = 0
        written = 0

        if os.path.exists(args.out):
            os.remove(args.out)

        with zipfile.ZipFile(args.out, 'w', zipfile.ZIP_DEFLATED) as zout:
            for item in zin.infolist():
                name = item.filename
                if is_signature_block(name) or name in extra_drop:
                    dropped += 1
                    continue
                if name in overrides:
                    with open(overrides[name], 'rb') as f:
                        data = f.read()
                    replaced += 1
                else:
                    data = zin.read(name)

                ni = zipfile.ZipInfo(name, date_time=item.date_time)
                # 必须沿用原始压缩方式：resources.arsc 等条目要求 STORED
                ni.compress_type = item.compress_type
                ni.external_attr = item.external_attr
                zout.writestr(ni, data)
                written += 1

        # 追加原包中不存在的新文件
        added = 0
        with zipfile.ZipFile(args.out, 'a', zipfile.ZIP_DEFLATED) as zout:
            for arc, full in sorted(overrides.items()):
                if arc in existing or arc in extra_drop or is_signature_block(arc):
                    continue
                with open(full, 'rb') as f:
                    data = f.read()
                ni = zipfile.ZipInfo(arc, date_time=(2026, 1, 1, 0, 0, 0))
                ni.compress_type = zipfile.ZIP_DEFLATED
                ni.external_attr = 0o644 << 16
                zout.writestr(ni, data)
                added += 1
                print('  新增:', arc, len(data), 'bytes')

    print(f'完成：写入 {written} 条，覆盖 {replaced} 条，新增 {added} 条，删除 {dropped} 条')
    print('输出:', args.out, os.path.getsize(args.out), 'bytes')

if __name__ == '__main__':
    main()
