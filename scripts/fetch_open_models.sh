#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EXT_DIR="$ROOT_DIR/data/external"
RIME_DIR="$EXT_DIR/rime-ice"
LM_DIR="$EXT_DIR/lm"

mkdir -p "$RIME_DIR/cn_dicts" "$RIME_DIR/en_dicts" "$LM_DIR"

echo "==> [1/2] Downloading iDvel/rime-ice (300k+ Chinese + English dictionaries)..."
BASE_RAW="https://raw.githubusercontent.com/iDvel/rime-ice/main"
for rel in \
    "cn_dicts/8105.dict.yaml" \
    "cn_dicts/base.dict.yaml" \
    "cn_dicts/ext.dict.yaml" \
    "cn_dicts/tencent.dict.yaml" \
    "en_dicts/en.dict.yaml" \
    "en_dicts/en_ext.dict.yaml"; do
    dst="$RIME_DIR/$rel"
    if [ -s "$dst" ]; then
        echo "  [cached] $rel"
    else
        echo "  [fetch]  $rel"
        curl -fL --retry 3 --connect-timeout 15 "$BASE_RAW/$rel" -o "$dst"
    fi
done

echo "==> [2/2] Downloading Fcitx libime Chinese 3-gram ARPA Language Model..."
ARPA_OUT="$LM_DIR/lm_sc.arpa"
if [ -s "$ARPA_OUT" ]; then
    echo "  [cached] $ARPA_OUT"
else
    # Discover latest available lm_sc.arpa archive from download.fcitx-im.org/data/
    INDEX_HTML="$(curl -fsSL --connect-timeout 15 https://download.fcitx-im.org/data/)"
    if command -v zstd >/dev/null 2>&1; then
        TAR_NAME="$(printf '%s\n' "$INDEX_HTML" | grep -oE 'lm_sc\.arpa-[0-9]+\.tar\.zst' | sort -V | tail -n 1 || true)"
    else
        TAR_NAME=""
    fi
    if [ -z "$TAR_NAME" ]; then
        # Fallback to .tar.bz2 or .tar.xz which macOS bsdtar extracts natively without zstd!
        TAR_NAME="$(printf '%s\n' "$INDEX_HTML" | grep -oE 'lm_sc(\.3gm)?\.arpa-[0-9]+\.tar\.(bz2|xz|gz)' | sort -V | tail -n 1 || true)"
    fi
    if [ -z "$TAR_NAME" ]; then
        # Last resort: grab latest .tar.zst and check if macOS tar supports it natively
        TAR_NAME="$(printf '%s\n' "$INDEX_HTML" | grep -oE 'lm_sc\.arpa-[0-9]+\.tar\.zst' | sort -V | tail -n 1 || true)"
    fi

    if [ -z "$TAR_NAME" ]; then
        echo "ERROR: Could not discover lm_sc.arpa archive on download.fcitx-im.org/data/"
        exit 1
    fi

    ARCHIVE_PATH="$LM_DIR/$TAR_NAME"
    echo "  [fetch]  https://download.fcitx-im.org/data/$TAR_NAME"
    curl -fL --retry 3 --connect-timeout 20 "https://download.fcitx-im.org/data/$TAR_NAME" -o "$ARCHIVE_PATH"

    echo "  [extract] $TAR_NAME..."
    if [[ "$TAR_NAME" == *.tar.zst ]]; then
        if command -v zstd >/dev/null 2>&1; then
            zstd -dc "$ARCHIVE_PATH" | tar -xf - -C "$LM_DIR"
        else
            tar --zstd -xf "$ARCHIVE_PATH" -C "$LM_DIR"
        fi
    else
        tar -xf "$ARCHIVE_PATH" -C "$LM_DIR"
    fi

    # Normalize extracted filename to lm_sc.arpa
    EXTRACTED="$(find "$LM_DIR" -maxdepth 2 -type f -name '*.arpa' | head -n 1)"
    if [ -n "$EXTRACTED" ] && [ "$EXTRACTED" != "$ARPA_OUT" ]; then
        mv "$EXTRACTED" "$ARPA_OUT"
    fi
fi

ls -lh "$RIME_DIR/cn_dicts" "$RIME_DIR/en_dicts" "$ARPA_OUT"

WANXIANG_DIR="$EXT_DIR/wanxiang"
WANXIANG_ZIP="$EXT_DIR/wanxiang-base-dicts.zip"
mkdir -p "$WANXIANG_DIR"
if [ -s "$WANXIANG_DIR/zi.dict.yaml" ] && [ -s "$WANXIANG_DIR/jichu.dict.yaml" ]; then
    echo "  [cached] Wanxiang dictionaries ($WANXIANG_DIR)"
else
    echo "==> [3/3] Downloading amzxyz/rime_wanxiang base-dicts.zip (51K GBK/Ext-A~G chars + 1.65M modern words)..."
    curl -fL --retry 3 --connect-timeout 20 \
        "https://github.com/amzxyz/rime_wanxiang/releases/download/dict-nightly/base-dicts.zip" \
        -o "$WANXIANG_ZIP"
    if command -v unzip >/dev/null 2>&1; then
        unzip -qo "$WANXIANG_ZIP" -d "$WANXIANG_DIR"
    elif command -v python3 >/dev/null 2>&1; then
        python3 -m zipfile -e "$WANXIANG_ZIP" "$WANXIANG_DIR"
    elif command -v python >/dev/null 2>&1; then
        python -m zipfile -e "$WANXIANG_ZIP" "$WANXIANG_DIR"
    else
        tar -xf "$WANXIANG_ZIP" -C "$WANXIANG_DIR"
    fi
fi

echo "✅ Open-source lexicon (Rime-Ice + Wanxiang) & ARPA language model downloaded!"
