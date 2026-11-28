#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP_SRC="$ROOT_DIR/build/FlowIME.app"
SETTINGS_SRC="$ROOT_DIR/build/FlowIMESettings.app"
IME_DEST_DIR="$HOME/Library/Input Methods"
APP_DST="$IME_DEST_DIR/FlowIME.app"
SETTINGS_DEST_DIR="$HOME/Applications"
SETTINGS_DST="$SETTINGS_DEST_DIR/FlowIMESettings.app"

if [ ! -d "$APP_SRC" ] || [ ! -d "$SETTINGS_SRC" ]; then
    echo "App bundles not found. Building first..."
    bash "$ROOT_DIR/scripts/build.sh"
fi

echo "==> Installing FlowIME.app to $IME_DEST_DIR..."
mkdir -p "$IME_DEST_DIR"
killall FlowIME 2>/dev/null || true
rm -rf "$APP_DST"
cp -R "$APP_SRC" "$APP_DST"

echo "==> Installing FlowIMESettings.app to $SETTINGS_DEST_DIR..."
mkdir -p "$SETTINGS_DEST_DIR"
killall FlowIMESettings 2>/dev/null || true
rm -rf "$SETTINGS_DST"
cp -R "$SETTINGS_SRC" "$SETTINGS_DST"

echo "✅ Installed:"
echo "   Input Method:   $APP_DST"
echo "   Settings Panel: $SETTINGS_DST"
echo ""
echo "打开可视化设置面板："
echo "   open \"$SETTINGS_DST\""
echo ""
echo "在 macOS 中启用输入法："
echo "  1. 打开「系统设置」→「键盘」→「文字输入」→「输入法」→ 点击「编辑...」"
echo "  2. 点击左下角「+」→ 选择「简体中文」→ 添加「清流输入法 (FlowIME)」"
echo "  3. 首次安装如列表中暂未出现，注销并重新登录一次 macOS 即可刷新"
