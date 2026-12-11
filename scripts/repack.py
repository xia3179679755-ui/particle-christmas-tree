import zipfile, os, sys

BASE = os.path.dirname(os.path.abspath(__file__))
SRC_APK = os.path.join(BASE, '..', '..', 'christmas-tree-apk', 'gesture-christmas-tree.apk')
NEW_HTML = os.path.join(BASE, 'stage', 'assets', 'public', 'index.html')
OUT_APK = os.path.join(BASE, 'unsigned.apk')

DROP = {
    'META-INF/ANDROIDD.RSA',
    'META-INF/ANDROIDD.SF',
    'META-INF/MANIFEST.MF',
    'assets/public/vendor/mediapipe/vision_wasm_module_internal.js',
    'assets/public/vendor/mediapipe/vision_wasm_module_internal.wasm',
    'assets/public/vendor/mediapipe/vision_wasm_nosimd_internal.js',
    'assets/public/vendor/mediapipe/vision_wasm_nosimd_internal.wasm',
    'assets/public/vendor/three-addons/postprocessing/EffectComposer.js',
    'assets/public/vendor/three-addons/postprocessing/MaskPass.js',
    'assets/public/vendor/three-addons/postprocessing/Pass.js',
    'assets/public/vendor/three-addons/postprocessing/RenderPass.js',
    'assets/public/vendor/three-addons/postprocessing/ShaderPass.js',
    'assets/public/vendor/three-addons/postprocessing/UnrealBloomPass.js',
    'assets/public/vendor/three-addons/shaders/CopyShader.js',
    'assets/public/vendor/three-addons/shaders/LuminosityHighPassShader.js',
}
STAGE = os.path.join(BASE, 'stage')

# stage/ 下的所有文件都作为覆盖源：既替换已存在的条目，也新增原包里没有的文件
# （例如 Rust/C 内核产出的 assets/public/vendor/particle-kernel.wasm）
overrides = {}
for root, _dirs, files in os.walk(STAGE):
    for name in files:
        full = os.path.join(root, name)
        arc = os.path.relpath(full, STAGE).replace(os.sep, '/')
        overrides[arc] = full

def read_override(arc):
    with open(overrides[arc], 'rb') as f:
        return f.read()

new_html = read_override('assets/public/index.html')

zin = zipfile.ZipFile(SRC_APK)
if os.path.exists(OUT_APK):
    os.remove(OUT_APK)

written = 0
replaced = 0
with zipfile.ZipFile(OUT_APK, 'w', zipfile.ZIP_DEFLATED) as zo:
    for i in zin.infolist():
        if i.filename in DROP:
            continue
        if i.filename in overrides:
            data = read_override(i.filename)
            replaced += 1
        else:
            data = zin.read(i.filename)
        ni = zipfile.ZipInfo(i.filename, date_time=i.date_time)
        ni.compress_type = i.compress_type
        ni.external_attr = i.external_attr
        zo.writestr(ni, data)
        written += 1

# 追加原包中不存在的新文件（例如内核 wasm）
existing = set(zin.namelist())
added = 0
with zipfile.ZipFile(OUT_APK, 'a', zipfile.ZIP_DEFLATED) as zo:
    for arc, full in sorted(overrides.items()):
        if arc in existing or arc in DROP:
            continue
        data = read_override(arc)
        ni = zipfile.ZipInfo(arc, date_time=(2026, 12, 11, 0, 0, 0))
        ni.compress_type = zipfile.ZIP_DEFLATED
        ni.external_attr = 0o644 << 16
        zo.writestr(ni, data)
        added += 1
        print('added:', arc, len(data), 'bytes')

print('entries written:', written, 'replaced:', replaced, 'added:', added)
print('size:', os.path.getsize(OUT_APK))

check = zipfile.ZipFile(OUT_APK)
payload = check.read('assets/public/index.html')
print('html bytes in apk:', len(payload), 'match:', payload == new_html)
try:
    kern = check.read('assets/public/vendor/particle-kernel.wasm')
    print('kernel wasm in apk:', len(kern), 'bytes, magic:', kern[:4])
except KeyError:
    print('kernel wasm MISSING')
print('residue check: busuanzi=', b'busuanzi' in payload, 'header_blocks=', payload.count(b'@Project: Grand Luxury'))
