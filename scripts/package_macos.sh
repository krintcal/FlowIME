#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"
DIST_DIR="$ROOT_DIR/dist"
STAGE_DIR="$BUILD_DIR/pkg_stage"
SCRIPTS_STAGE="$BUILD_DIR/pkg_scripts"
DMG_STAGE="$BUILD_DIR/dmg_stage"
VERSION="2.0.0"
ARCH="$(uname -m)"

if [ ! -d "$BUILD_DIR/FlowIME.app" ] || [ ! -d "$BUILD_DIR/FlowIMESettings.app" ]; then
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
cp -R "$BUILD_DIR/FlowIMESettings.app" "$STAGE_DIR/Applications/FlowIMESettings.app"

# Postinstall script: refresh Input Method process & register FlowIME with macOS TIS
cat > "$SCRIPTS_STAGE/postinstall" <<'POST'
#!/usr/bin/env bash
set -euo pipefail
killall FlowIME 2>/dev/null || true
killall FlowIMESettings 2>/dev/null || true
# Register input source in macOS Carbon TIS database if swift is available or via open
if [ -d "/Library/Input Methods/FlowIME.app" ]; then
    chmod -R a+rX "/Library/Input Methods/FlowIME.app" || true
fi
if [ -d "/Applications/FlowIMESettings.app" ]; then
    chmod -R a+rX "/Applications/FlowIMESettings.app" || true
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
    --version "$VERSION" \
    --install-location "/" \
    "$COMP_PKG"

echo "==> [3/4] Building distribution installer FlowIME-macOS-${ARCH}.pkg..."
FINAL_PKG="$DIST_DIR/FlowIME-macOS-${ARCH}.pkg"
productbuild \
    --package "$COMP_PKG" \
    --identifier "com.flowime.installer.FlowIME" \
    --version "$VERSION" \
    "$FINAL_PKG"

echo "==> [4/4] Building macOS Disk Image FlowIME-macOS-${ARCH}.dmg..."
cp "$FINAL_PKG" "$DMG_STAGE/双击安装清流输入法.pkg"
cp -R "$BUILD_DIR/FlowIMESettings.app" "$DMG_STAGE/FlowIMESettings.app"
cat > "$DMG_STAGE/安装与使用说明.txt" <<'TXT'
清流输入法 FlowIME v2.0 (macOS)

【安装步骤】
1. 双击「双击安装清流输入法.pkg」，按向导完成一键安装：
   - 自动将输入法核心部署到 /Library/Input Methods/FlowIME.app
   - 自动将可视化设置面板安装到 /Applications/FlowIMESettings.app
2. 打开「系统设置」→「键盘」→「文字输入」→「输入法」→ 点击「编辑...」→「+」→「简体中文」→ 添加「清流输入法 (FlowIME)」。
   （首次安装如列表未即时刷新，注销并重新登录一次 macOS 即可。）

【如何打开设置面板与词库录入】
- 方式一：聚焦搜索（Cmd+Space）输入「FlowIMESettings」或从「应用程序」打开。
- 方式二：切换到清流输入法后，点击屏幕右上角输入法图标 → 选择「偏好设置与词库管理...」。
- 面板内自带「实时打字演练场」，可免重启直接体验 187 万大词库、句中中英混输、5×5 网格与拖拽导词。
TXT

FINAL_DMG="$DIST_DIR/FlowIME-macOS-${ARCH}.dmg"
rm -f "$FINAL_DMG"
hdiutil create \
    -volname "清流输入法 FlowIME v${VERSION}" \
    -srcfolder "$DMG_STAGE" \
    -ov \
    -format UDZO \
    "$FINAL_DMG"

echo ""
echo "✅ macOS installers packaged successfully!"
ls -lh "$FINAL_PKG" "$FINAL_DMG"
