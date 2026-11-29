<div align="center">

# FlowIME

**现代跨平台开源中文输入法 · C++20 共核 · 原生 macOS & Windows**

[![Release](https://img.shields.io/github/v/release/krintcal/FlowIME?include_prereleases&style=flat-square&color=07C160)](https://github.com/krintcal/FlowIME/releases)
[![Build](https://img.shields.io/github/actions/workflow/status/krintcal/FlowIME/release.yml?style=flat-square)](https://github.com/krintcal/FlowIME/actions)
[![Platform](https://img.shields.io/badge/platform-macOS%20arm64%20%7C%20Windows%20x64-blue?style=flat-square)](https://github.com/krintcal/FlowIME/releases)

[下载最新安装包 (Releases)](https://github.com/krintcal/FlowIME/releases/latest) · [快捷键速查](#快捷键速查) · [本地构建](#本地构建与打包)

</div>

---

## 界面预览

| 浅色原生毛玻璃候选窗 | 深色磨砂候选窗 |
| :---: | :---: |
| ![Light Candidate](docs/screenshots/candidate_light.png) | ![Dark Candidate](docs/screenshots/candidate_dark.png) |

<p align="center">
  <img src="docs/screenshots/settings_input.png" alt="FlowIME Settings" width="760" />
</p>

---

## 核心特性

- **89 万精选词条 + 88 万 2/3-gram 语言模型（无损瘦身）**：基于 `FDICT003` SoA 16-bit 量化与零拷贝 `mmap`（桌面词典瘦身至 **70.4 MB**，安装包约 **40 MB**，移动端档位仅 **23 MB**）；125 题综合准确率基准 **Top-1 96.0%**，增量按键实测 **P99 延迟 ≈ 2.0 ms**。
- **全场景智能纠错 + 动态自动造词**：
  - 全拼支持**漏键补全**（`sogoushurufa→搜狗输入法`、`wexin→微信`、`dianao→电脑`、`jintan→今天`、`pengyu→朋友`）、邻键误触、韵母颠倒（`gn→ng`）、跨音节错位与多敲去重；
  - 双拼（小鹤 / 自然码 / 微软 / 搜狗）支持双键倒序与邻键容错；
  - 连续两次输入相同词组自动晋升为个人词典首候选词。
- **日常高频体验打磨**：
  - 网址 / 邮箱 / 路径自动半角直出（`https://`、`www.`、`user@gmail.com`）；
  - `, / .` 翻页、`Ctrl + .` 中英文标点切换、`Ctrl + Shift + F` 简繁一键切换（内置词级歧义转换如 `头发→頭髮`、`输入法→輸入法`）；
  - `Caps Lock` 原生大写直出、macOS 密码框安全输入（Secure Input）自动绕过、终端/IDE 按 `Esc` 自动切英文；
  - 声形辅助码（`li;m→李`、`he;s→河`）、句内锁词（`Shift + ←/→`）、以词定字（`[` / `]`）、`v` 模式计算器/财务大写、`u` 模式拆字、`Ctrl + Z` 撤销上屏。
- **原生双端界面 + 5 套视觉风格 & JSON 皮肤 DIY**：
  - **macOS**：常驻 IMKit 进程彻底剥离 SwiftUI（仅 **1.2 MB**），AppKit/CALayer 实时候选窗内置 **5 套视觉风格**（原生毛玻璃 / 微信清雅 / 极简扁平 / 纸感护眼 / 紧凑极客）、4 种序号样式（`1 2 3` / `1. 2. 3.` / `① ② ③` / 隐藏）与 **JSON 皮肤一键导入/导出**；独立 SwiftUI 设置应用按需启动。
  - **Windows**：TSF COM 输入法 + Windows 11 亚克力毛玻璃 / DWM 圆角候选窗（GDI+ 抗锯齿胶囊 + 明暗自适应）+ 高 DPI 原生设置面板。
- **隐私优先**：离线本地解码、纯内存可选剪贴板历史、纯本地计数输入统计（不记录具体文本，绝不后台静默联网）、支持 iCloud / 网盘目录 CRDT 多端无冲突同步。

---

## 快捷键速查

| 快捷键 | 功能 |
| :--- | :--- |
| `Shift` | 切换中 / 英文模式（支持左右键自定义） |
| `Ctrl + .` | 切换中文标点 / 英文标点 |
| `Ctrl + Shift + F` | 切换简体中文 / 繁体中文 |
| `,` / `.` 或 `-` / `=` | 候选词上下翻页 |
| `Option + ↓` | 展开 / 收起 5×5 多行选字网格 |
| `Shift + ← / →` | 句内锁词（锁定局部词段，整句自动重算） |
| `Option + ← / →` | 拼音内移动光标改字 |
| `[` / `]` | 以词定字（选当前候选首字 / 尾字） |
| `Ctrl + Z` | 撤销上屏并恢复候选栏 |
| `v` 开头 / `u` 开头 | 计算器与财务大写（如 `v12*(3+4)`）/ 拆字查音（如 `uhuohuohuo`） |

---

## 下载安装

直接前往 [Releases 页面](https://github.com/krintcal/FlowIME/releases/latest) 下载：

- **macOS (Apple Silicon)**：`FlowIME-macOS-arm64.pkg`（一键安装并自动注册启用，升级完全保留个人词库）
- **Windows (x64)**：`FlowIME-Windows-x64-Setup.exe` 或绿色版 `FlowIME-Windows-x64-Portable.zip`

---

## 本地构建与打包

### macOS

```bash
# 1. 拉取雾凇拼音词库 + 3-gram ARPA 语言模型
bash scripts/fetch_open_models.sh

# 2. 编译 C++20 核心、压制 FDICT003 词典、运行 11 项核心单测并生成 .app
bash scripts/build.sh

# 3. 打包标准安装包（dist/FlowIME-macOS-arm64.pkg 与 .dmg）
bash scripts/package_macos.sh
```

### Windows (MSVC + CMake)

```powershell
cmake -B build-win -A x64
cmake --build build-win --config Release --parallel
bash scripts/fetch_open_models.sh
python data/generate_base_data.py
.\build-win\Release\dict_compiler.exe build-full --profile desktop --rime-dir data\external\rime-ice --extra-entries data\base_entries.tsv --extra-english data\base_english.tsv --arpa data\external\lm\lm_sc.arpa --out build-win\data\base.fdict
.\build-win\Release\test_core.exe build-win\data data\sample_import_tech.txt
```
