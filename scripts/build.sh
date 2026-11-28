#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
APP_BUNDLE="$BUILD_DIR/FlowIME.app"
SETTINGS_BUNDLE="$BUILD_DIR/FlowIMESettings.app"
SDK_PATH="$(xcrun --show-sdk-path)"

mkdir -p "$BUILD_DIR/obj" "$BUILD_DIR/data"

echo "==> [1/7] Generating curated starter / override entries..."
python3 "$ROOT_DIR/data/generate_base_data.py"

echo "==> [2/7] Compiling C++20 cross-platform core (libflowime.a)..."
CXX_FLAGS=(-std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter "-I$ROOT_DIR/core/include" -isysroot "$SDK_PATH")
CORE_SRCS=(
    "$ROOT_DIR/core/src/pinyin.cpp"
    "$ROOT_DIR/core/src/lexicon.cpp"
    "$ROOT_DIR/core/src/user_db.cpp"
    "$ROOT_DIR/core/src/reranker.cpp"
    "$ROOT_DIR/core/src/sync.cpp"
    "$ROOT_DIR/core/src/decoder.cpp"
    "$ROOT_DIR/core/src/extensions.cpp"
    "$ROOT_DIR/core/src/engine.cpp"
    "$ROOT_DIR/core/src/flowime_c.cpp"
)

OBJ_FILES=()
for src in "${CORE_SRCS[@]}"; do
    base="$(basename "$src" .cpp)"
    obj="$BUILD_DIR/obj/$base.o"
    clang++ "${CXX_FLAGS[@]}" -c "$src" -o "$obj"
    OBJ_FILES+=("$obj")
done

ar rcs "$BUILD_DIR/libflowime.a" "${OBJ_FILES[@]}"

echo "==> [3/7] Building dict_compiler CLI & FDICT003 quantized desktop/mobile packages..."
clang++ "${CXX_FLAGS[@]}" "$ROOT_DIR/core/tools/dict_compiler.cpp" "$BUILD_DIR/libflowime.a" -lsqlite3 -o "$BUILD_DIR/dict_compiler"

RIME_DIR="$ROOT_DIR/data/external/rime-ice"
ARPA_FILE="$ROOT_DIR/data/external/lm/lm_sc.arpa"
BASE_FDICT="$BUILD_DIR/data/base.fdict"
MOBILE_FDICT="$BUILD_DIR/data/mobile.fdict"

# Check if existing base.fdict is already FDICT003
NEED_BUILD=1
if [ -s "$BASE_FDICT" ] && [ "${FLOWIME_REBUILD_DICT:-0}" != "1" ]; then
    MAGIC="$(head -c 8 "$BASE_FDICT" 2>/dev/null || true)"
    if [ "$MAGIC" = "FDICT003" ]; then
        NEED_BUILD=0
        echo "    [cached] Reusing FDICT003 $BASE_FDICT"
    fi
fi

if [ "$NEED_BUILD" = "1" ]; then
    if [ -d "$RIME_DIR/cn_dicts" ]; then
        EXTRA_ARGS=()
        if [ -f "$ARPA_FILE" ]; then EXTRA_ARGS+=(--arpa "$ARPA_FILE"); fi
        "$BUILD_DIR/dict_compiler" build-full \
            --profile desktop \
            --rime-dir "$RIME_DIR" \
            --extra-entries "$ROOT_DIR/data/base_entries.tsv" \
            --extra-english "$ROOT_DIR/data/base_english.tsv" \
            "${EXTRA_ARGS[@]}" \
            --out "$BASE_FDICT"

        "$BUILD_DIR/dict_compiler" build-full \
            --profile mobile \
            --rime-dir "$RIME_DIR" \
            --extra-entries "$ROOT_DIR/data/base_entries.tsv" \
            --extra-english "$ROOT_DIR/data/base_english.tsv" \
            "${EXTRA_ARGS[@]}" \
            --out "$MOBILE_FDICT"
    else
        "$BUILD_DIR/dict_compiler" build \
            "$ROOT_DIR/data/base_entries.tsv" \
            "$ROOT_DIR/data/base_bigrams.tsv" \
            "$ROOT_DIR/data/base_english.tsv" \
            "$BASE_FDICT"
    fi
fi

echo "==> [4/7] Building & running v2 C++ core unit tests and incremental latency benchmark..."
clang++ "${CXX_FLAGS[@]}" "$ROOT_DIR/core/tests/test_core.cpp" "$BUILD_DIR/libflowime.a" -lsqlite3 -o "$BUILD_DIR/test_core"
"$BUILD_DIR/test_core" "$BUILD_DIR/data" "$ROOT_DIR/data/sample_import_tech.txt"

echo "==> [5/7] Compiling macOS IMKit App (FlowIME.app)..."
mkdir -p "$APP_BUNDLE/Contents/MacOS" "$APP_BUNDLE/Contents/Resources"

python3 - "$APP_BUNDLE/Contents/Resources/menu_icon.png" <<'PY'
import struct, zlib, sys
w, h = 36, 36
pixels = bytearray(w * h * 4)
def set_px(x, y, a=255):
    if 0 <= x < w and 0 <= y < h:
        i = (y * w + x) * 4
        pixels[i:i+4] = bytes([0, 0, 0, a])
for y in range(4, 32):
    for x in range(4, 32):
        border = (x in (4,5,30,31) or y in (4,5,30,31))
        corner = (x < 7 and y < 7) or (x > 28 and y < 7) or (x < 7 and y > 28) or (x > 28 and y > 28)
        if border and not corner: set_px(x, y, 235)
for x in range(11, 25):
    for y in (11, 12, 13): set_px(x, y, 240)
for x in range(11, 22):
    for y in (18, 19): set_px(x, y, 240)
for y in range(11, 26):
    for x in (11, 12, 13): set_px(x, y, 240)
def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
raw = b"".join(b"\x00" + bytes(pixels[y*w*4:(y+1)*w*4]) for y in range(h))
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
with open(sys.argv[1], "wb") as f: f.write(png)
PY

COMMON_SWIFT_FLAGS=(
    -swift-version 5
    -O
    -sdk "$SDK_PATH"
    -import-objc-header "$ROOT_DIR/platforms/macos/Bridging-Header.h"
    -I "$ROOT_DIR/core/include"
    "$BUILD_DIR/libflowime.a"
    -Xlinker -lc++
    -Xlinker -lsqlite3
    -framework AppKit
    -framework SwiftUI
    -framework QuartzCore
    -framework Carbon
    -framework CoreML
    -framework ApplicationServices
    -framework UniformTypeIdentifiers
)

swiftc \
    "${COMMON_SWIFT_FLAGS[@]}" \
    -framework InputMethodKit \
    "$ROOT_DIR/platforms/macos/Sources/EngineBridge.swift" \
    "$ROOT_DIR/platforms/macos/Sources/InputSourceRegistrar.swift" \
    "$ROOT_DIR/platforms/macos/Sources/ClipboardManager.swift" \
    "$ROOT_DIR/platforms/macos/Sources/CoreMLReranker.swift" \
    "$ROOT_DIR/platforms/macos/Sources/CandidatePanel.swift" \
    "$ROOT_DIR/platforms/macos/Sources/ModeIndicatorWindow.swift" \
    "$ROOT_DIR/platforms/macos/Sources/SettingsWindow.swift" \
    "$ROOT_DIR/platforms/macos/Sources/FlowInputController.swift" \
    "$ROOT_DIR/platforms/macos/Sources/main.swift" \
    -o "$APP_BUNDLE/Contents/MacOS/FlowIME"

cp "$ROOT_DIR/platforms/macos/Info.plist" "$APP_BUNDLE/Contents/Info.plist"
cp "$BASE_FDICT" "$APP_BUNDLE/Contents/Resources/base.fdict"
mkdir -p "$APP_BUNDLE/Contents/Resources/zh-Hans.lproj" \
         "$APP_BUNDLE/Contents/Resources/zh_CN.lproj" \
         "$APP_BUNDLE/Contents/Resources/en.lproj"
cp "$ROOT_DIR/platforms/macos/Resources/zh-Hans.lproj/InfoPlist.strings" "$APP_BUNDLE/Contents/Resources/zh-Hans.lproj/InfoPlist.strings"
cp "$ROOT_DIR/platforms/macos/Resources/zh-Hans.lproj/InfoPlist.strings" "$APP_BUNDLE/Contents/Resources/zh_CN.lproj/InfoPlist.strings"
cp "$ROOT_DIR/platforms/macos/Resources/en.lproj/InfoPlist.strings" "$APP_BUNDLE/Contents/Resources/en.lproj/InfoPlist.strings"
if [ -f "$ROOT_DIR/platforms/macos/Resources/AppIcon.icns" ]; then
    cp "$ROOT_DIR/platforms/macos/Resources/AppIcon.icns" "$APP_BUNDLE/Contents/Resources/AppIcon.icns"
fi
codesign --force --deep --sign - "$APP_BUNDLE" 2>/dev/null || true

echo "==> [6/7] Compiling Standalone Visual Settings Panel (FlowIMESettings.app)..."
mkdir -p "$SETTINGS_BUNDLE/Contents/MacOS" "$SETTINGS_BUNDLE/Contents/Resources"

swiftc \
    "${COMMON_SWIFT_FLAGS[@]}" \
    "$ROOT_DIR/platforms/macos/Sources/EngineBridge.swift" \
    "$ROOT_DIR/platforms/macos/Sources/InputSourceRegistrar.swift" \
    "$ROOT_DIR/platforms/macos/Sources/ClipboardManager.swift" \
    "$ROOT_DIR/platforms/macos/Sources/CoreMLReranker.swift" \
    "$ROOT_DIR/platforms/macos/Sources/CandidatePanel.swift" \
    "$ROOT_DIR/platforms/macos/Sources/SettingsWindow.swift" \
    "$ROOT_DIR/platforms/macos/Sources/SettingsMain.swift" \
    -o "$SETTINGS_BUNDLE/Contents/MacOS/FlowIMESettings"

cp "$ROOT_DIR/platforms/macos/SettingsInfo.plist" "$SETTINGS_BUNDLE/Contents/Info.plist"
if [ -f "$ROOT_DIR/platforms/macos/Resources/AppIcon.icns" ]; then
    cp "$ROOT_DIR/platforms/macos/Resources/AppIcon.icns" "$SETTINGS_BUNDLE/Contents/Resources/AppIcon.icns"
fi
codesign --force --deep --sign - "$SETTINGS_BUNDLE" 2>/dev/null || true

echo "==> [7/7] Build verification complete!"
echo ""
echo "✅ FlowIME v2.0 Build succeeded!"
echo "   Input Method:   $APP_BUNDLE"
echo "   Settings Panel: $SETTINGS_BUNDLE"
echo "   Desktop Dict:   $BASE_FDICT"
if [ -f "$MOBILE_FDICT" ]; then echo "   Mobile Dict:    $MOBILE_FDICT"; fi
