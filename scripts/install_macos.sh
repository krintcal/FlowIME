#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP_SRC="$ROOT_DIR/build/FlowIME.app"
SETTINGS_SRC="$ROOT_DIR/build/app/FlowIME.app"
IME_DEST_DIR="$HOME/Library/Input Methods"
APP_DST="$IME_DEST_DIR/FlowIME.app"
SETTINGS_DEST_DIR="$HOME/Applications"
SETTINGS_DST="$SETTINGS_DEST_DIR/FlowIME.app"

if [ ! -d "$APP_SRC" ] || [ ! -d "$SETTINGS_SRC" ]; then
    echo "App bundles not found. Building first..."
    bash "$ROOT_DIR/scripts/build.sh"
fi

# Prevent dual-copy conflict if system-level .pkg installation exists
if [ -d "/Library/Input Methods/FlowIME.app" ]; then
    echo "⚠️  检测到系统目录已有 /Library/Input Methods/FlowIME.app（由 .pkg 安装）。"
    echo "   为避免双份冲突，建议直接使用 .pkg 覆盖升级："
    echo "   open \"$ROOT_DIR/dist/FlowIME-macOS-$(uname -m).pkg\""
    exit 0
fi

echo "==> Installing FlowIME to $IME_DEST_DIR..."
mkdir -p "$IME_DEST_DIR" "$SETTINGS_DEST_DIR"
killall FlowIME FlowIMEApp FlowIMESettings 2>/dev/null || true
rm -rf "$APP_DST" "$SETTINGS_DST" "$SETTINGS_DEST_DIR/FlowIMESettings.app"
cp -R "$APP_SRC" "$APP_DST"
cp -R "$SETTINGS_SRC" "$SETTINGS_DST"

echo "==> Registering input source with macOS TIS (no logout required)..."
"$SETTINGS_DST/Contents/MacOS/FlowIMEApp" --register-ime || true

echo "✅ Installed & registered!"
echo "   Input Method:  $APP_DST"
echo "   Companion App: $SETTINGS_DST"
