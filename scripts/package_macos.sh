#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
DIST_DIR="$ROOT_DIR/dist"
STAGE_DIR="$BUILD_DIR/pkg_stage"
SCRIPTS_STAGE="$BUILD_DIR/pkg_scripts"
DMG_STAGE="$BUILD_DIR/dmg_stage"
VERSION="0.2.0-beta"
PKG_VERSION="0.2.0"
ARCH="$(uname -m)"

if [ ! -d "$BUILD_DIR/FlowIME.app" ] || [ ! -d "$BUILD_DIR/app/FlowIME.app" ]; then
    bash "$ROOT_DIR/scripts/build.sh"
fi

rm -rf "$STAGE_DIR" "$SCRIPTS_STAGE" "$DMG_STAGE"
mkdir -p "$DIST_DIR" \
         "$STAGE_DIR/Library/Input Methods" \
         "$STAGE_DIR/Applications" \
         "$SCRIPTS_STAGE" \
         "$DMG_STAGE"

echo "==> [1/4] Staging macOS .app bundles..."
cp -R "$BUILD_DIR/FlowIME.app" "$STAGE_DIR/Library/Input Methods/FlowIME.app"
cp -R "$BUILD_DIR/app/FlowIME.app" "$STAGE_DIR/Applications/FlowIME.app"

# Postinstall:
# 1. Remove any legacy FlowIMESettings.app & user-level duplicate FlowIME.app to prevent conflicts!
# 2. Refresh LaunchServices database (lsregister -f).
# 3. Call Carbon TISRegisterInputSource + TISEnableInputSource inside console user's Aqua session!
cat > "$SCRIPTS_STAGE/postinstall" <<'POST'
#!/usr/bin/env bash
set -euo pipefail

killall FlowIME 2>/dev/null || true
killall FlowIMEApp 2>/dev/null || true
killall FlowIMESettings 2>/dev/null || true

# Clean up legacy FlowIMESettings.app replaced by /Applications/FlowIME.app
rm -rf "/Applications/FlowIMESettings.app" 2>/dev/null || true

CONSOLE_USER="$(stat -f%Su /dev/console 2>/dev/null || true)"
if [ -n "$CONSOLE_USER" ] && [ "$CONSOLE_USER" != "root" ] && [ "$CONSOLE_USER" != "loginwindow" ]; then
    USER_HOME="$(dscl . -read "/Users/$CONSOLE_USER" NFSHomeDirectory 2>/dev/null | awk '{print $2}' || echo "/Users/$CONSOLE_USER")"
    # Prevent duplicate user-level & system-level conflicts (preserves ~/Library/Application Support/FlowIME user data!)
    rm -rf "$USER_HOME/Library/Input Methods/FlowIME.app" \
           "$USER_HOME/Applications/FlowIMESettings.app" \
           "$USER_HOME/Applications/FlowIME.app" 2>/dev/null || true
fi

chmod -R a+rX "/Library/Input Methods/FlowIME.app" 2>/dev/null || true
chmod -R a+rX "/Applications/FlowIME.app" 2>/dev/null || true

LSREG="/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister"
if [ -x "$LSREG" ]; then
    "$LSREG" -f "/Library/Input Methods/FlowIME.app" 2>/dev/null || true
    "$LSREG" -f "/Applications/FlowIME.app" 2>/dev/null || true
fi

# Register and enable input source inside logged-in user's live Aqua GUI session
if [ -n "$CONSOLE_USER" ] && [ "$CONSOLE_USER" != "root" ] && [ "$CONSOLE_USER" != "loginwindow" ]; then
    CONSOLE_UID="$(id -u "$CONSOLE_USER" 2>/dev/null || true)"
    if [ -n "$CONSOLE_UID" ]; then
        killall TextInputMenuAgent TextInputSwitcher 2>/dev/null || true
        launchctl asuser "$CONSOLE_UID" "/Applications/FlowIME.app/Contents/MacOS/FlowIMEApp" --register-ime 2>/dev/null || true
        # Auto-import bundled medical & clinical drug packs if not already imported
        if [ -f "/Applications/FlowIME.app/Contents/Resources/packs/医学临床综合词库.txt" ]; then
            launchctl asuser "$CONSOLE_UID" "/Applications/FlowIME.app/Contents/MacOS/FlowIMEApp" \
                --import-pack "/Applications/FlowIME.app/Contents/Resources/packs/医学临床综合词库.txt" "医学临床综合词库" 2>/dev/null || true
        fi
        if [ -f "/Applications/FlowIME.app/Contents/Resources/packs/临床药品与原研药词库.txt" ]; then
            launchctl asuser "$CONSOLE_UID" "/Applications/FlowIME.app/Contents/MacOS/FlowIMEApp" \
                --import-pack "/Applications/FlowIME.app/Contents/Resources/packs/临床药品与原研药词库.txt" "临床药品与原研药词库" 2>/dev/null || true
        fi
        # Restart FlowIME daemon so it immediately loads newly imported packs + updated base.fdict
        killall FlowIME 2>/dev/null || true
        launchctl asuser "$CONSOLE_UID" /usr/bin/open -a "/Applications/FlowIME.app" 2>/dev/null || true
    fi
fi

exit 0
POST
chmod +x "$SCRIPTS_STAGE/postinstall"

echo "==> [2/4] Building component pkg with pkgbuild..."
COMP_PKG="$BUILD_DIR/FlowIME-component.pkg"
pkgbuild \
    --root "$STAGE_DIR" \
    --scripts "$SCRIPTS_STAGE" \
    --identifier "com.flowime.pkg.FlowIME" \
    --version "$PKG_VERSION" \
    --install-location "/" \
    "$COMP_PKG"

echo "==> [3/4] Building distribution installer FlowIME-macOS-${ARCH}.pkg..."
FINAL_PKG="$DIST_DIR/FlowIME-macOS-${ARCH}.pkg"
productbuild \
    --package "$COMP_PKG" \
    --identifier "com.flowime.installer.FlowIME" \
    --version "$PKG_VERSION" \
    "$FINAL_PKG"

echo "==> [4/4] Building macOS Disk Image FlowIME-macOS-${ARCH}.dmg..."
cp "$FINAL_PKG" "$DMG_STAGE/Install FlowIME.pkg"
cp -R "$BUILD_DIR/app/FlowIME.app" "$DMG_STAGE/FlowIME.app"
cat > "$DMG_STAGE/README.txt" <<'TXT'
FlowIME v0.2.0-beta (macOS)

【一键安装（免注销自动注册）】
1. 双击「Install FlowIME.pkg」，按向导完成安装：
   - 输入法核心部署到 /Library/Input Methods/FlowIME.app
   - 可视化设置应用安装到 /Applications/FlowIME.app
   - 自动清理旧版本残留（完全保留个人词库与偏好数据）
   - 自动调用 macOS Carbon TIS 注册并启用输入源，无需注销即可使用！
2. 如需确认：打开「系统设置 → 键盘 → 文字输入 → 输入法 → 编辑」即可看到「FlowIME」；
   或打开「应用程序 → FlowIME」点击左下角「一键注册并启用」。
TXT

FINAL_DMG="$DIST_DIR/FlowIME-macOS-${ARCH}.dmg"
rm -f "$FINAL_DMG"
hdiutil create \
    -volname "FlowIME v${VERSION}" \
    -srcfolder "$DMG_STAGE" \
    -ov \
    -format UDZO \
    "$FINAL_DMG"

echo ""
echo "✅ macOS installers packaged successfully!"
ls -lh "$FINAL_PKG" "$FINAL_DMG"
