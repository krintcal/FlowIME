# FlowIME 代码签名与公证配置指南（macOS & Windows）

FlowIME 的 GitHub Actions 发布流水线（`.github/workflows/release.yml`）已完整支持**条件自动签名与公证**：
- 未配置证书密钥时：自动降级为 ad-hoc / 未签名构建，不阻塞发布；
- 一旦在仓库 `Settings → Secrets and variables → Actions` 中填入下方 Secrets，每次推送 `v*` 标签将**全自动产出零系统警告的正式公证安装包**。

---

## 1. macOS（Apple Developer ID + Notarization）

需准备有效的 Apple Developer Program 账号（\$99/年），导出以下两张证书为 `.p12` 并 Base64 编码：
- `Developer ID Application`（用于签名 `.app`）
- `Developer ID Installer`（用于签名 `.pkg`）

在 GitHub Repository Secrets 中配置：

| Secret 名称 | 说明 |
| :--- | :--- |
| `MACOS_CERT_P12_BASE64` | 导出证书 `.p12` 的 Base64 内容（`base64 -i cert.p12 \| pbcopy`） |
| `MACOS_CERT_PASSWORD` | `.p12` 导入密码 |
| `MACOS_APP_SIGN_IDENTITY` | 例如 `Developer ID Application: Your Name (TEAMID)` |
| `MACOS_INSTALLER_SIGN_IDENTITY` | 例如 `Developer ID Installer: Your Name (TEAMID)` |
| `APPLE_ID` | Apple ID 邮箱 |
| `APPLE_APP_SPECIFIC_PASSWORD` | 在 appleid.apple.com 生成的 App 专用密码 |
| `APPLE_TEAM_ID` | 10 位 Apple Developer Team ID |

---

## 2. Windows（Authenticode 代码签名）

需准备 EV / OV 代码签名证书（`.pfx` / `.p12`），在 GitHub Repository Secrets 中配置：

| Secret 名称 | 说明 |
| :--- | :--- |
| `WIN_CERT_P12_BASE64` | 代码签名证书 `.pfx` 的 Base64 内容 |
| `WIN_CERT_PASSWORD` | 证书密码 |

配置完成后，CI 会自动通过 Windows SDK `signtool.exe`（RFC 3161 时间戳 `http://timestamp.digicert.com`）对 `FlowIMETSF.dll`、`FlowIMESettings.exe` 与 `FlowIME-Windows-x64-Setup.exe` 签名。

---

## 3. 未公证 Beta 版安装提示

在正式证书接入前，如果其他用户下载 Beta 版 `.pkg` 遇到 macOS Gatekeeper 提示「无法验证开发者」，只需：
- **方式 A**：在 Finder 中**右键点击** `FlowIME-macOS-arm64.pkg` → 选择「打开」→ 再次点击「打开」；
- **方式 B**：终端运行 `sudo installer -pkg ~/Downloads/FlowIME-macOS-arm64.pkg -target /`。
