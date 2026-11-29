<div align="center">

# FlowIME

**现代跨平台开源中文输入法 · C++20 共核 · 原生 macOS & Windows**

*极速离线解码 · 不断句完整上文联系 · 5 套结构级视觉风格 · 隐私零上报*

<p>
  <a href="https://github.com/krintcal/FlowIME/releases">
    <img src="https://img.shields.io/github/v/release/krintcal/FlowIME?include_prereleases&style=for-the-badge&color=07C160&label=Release" alt="Release" />
  </a>
  <a href="https://github.com/krintcal/FlowIME/actions">
    <img src="https://img.shields.io/github/actions/workflow/status/krintcal/FlowIME/release.yml?style=for-the-badge&label=CI%20Build" alt="Build" />
  </a>
  <img src="https://img.shields.io/badge/Platform-macOS%20arm64%20%7C%20Windows%20x64-0A84FF?style=for-the-badge" alt="Platform" />
  <img src="https://img.shields.io/badge/125--Case%20Top--1-96.8%25-10B981?style=for-the-badge" alt="Accuracy" />
  <img src="https://img.shields.io/badge/Privacy-100%25%20Offline-6366F1?style=for-the-badge" alt="Privacy" />
</p>

<p>
  <a href="https://github.com/krintcal/FlowIME/releases/latest"><strong>⬇️ 下载最新安装包</strong></a>
  &nbsp;·&nbsp;
  <a href="#视觉风格与外观-diy">🎨 5 套视觉风格</a>
  &nbsp;·&nbsp;
  <a href="#核心能力一览">⚡️ 核心能力</a>
  &nbsp;·&nbsp;
  <a href="#快捷键速查">⌨️ 快捷键</a>
  &nbsp;·&nbsp;
  <a href="#本地构建与打包">🛠️ 本地构建</a>
  &nbsp;·&nbsp;
  <a href="docs/SIGNING.md">🔐 签名公证指南</a>
</p>

</div>

---

## 为什么选择 FlowIME？

| 维度 | 实测指标 | 工程实现 |
| :--- | :--- | :--- |
| **输入准确率** | **Top-1 96.8%（121/125）**<br>**Top-3 97.6%（122/125）** | 89 万精选词条 + 88 万 2/3-gram + 不断句 16 字完整上文联系 + 长句 4-best 整句候选 |
| **按键响应延迟** | **平均 1.1 ms · P50 0.8 ms** | C++20 增量 Lattice 缓存 + 64-bit FNV-1a 零分配去重 + `FDICT003` 零拷贝 `mmap` |
| **体积与常驻占用** | **安装包 40 MB · 词典 70.4 MB**<br>**常驻 IMKit 仅 1.2 MB** | 彻底剥离 SwiftUI 出常驻输入法进程，设置应用按需启动；移动端词典档位仅 23 MB |
| **隐私与稳定性** | **100% 离线 · 零静默联网** | 跨版本 SQLite 自动快照迁移、本地崩溃堆栈捕获、一键导出脱敏诊断包 `.zip` |

---

## 界面预览

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/screenshots/candidate_light.png" alt="Light Candidate Panel" />
      <br /><sub><b>浅色原生毛玻璃候选窗</b>（连续圆角 · 顶部玻璃高光 · SF Symbols）</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/screenshots/candidate_dark.png" alt="Dark Candidate Panel" />
      <br /><sub><b>深色磨砂候选窗</b>（明暗自适应 · 5×5 多行选字网格 · 右键置顶/屏蔽）</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="docs/screenshots/settings_input.png" alt="FlowIME Settings" width="780" />
  <br /><sub><b>原生 macOS 偏好设置</b>（独立进程按需启动 · 首次 10 秒 4 步引导 · 实时外观预览与打字测试）</sub>
</p>

---

## 视觉风格与外观 DIY

「视觉风格」专注**骨架、造型、材质与字体差异**，「主题色」（5 套经典配色 + 自定义取色器）对**全部风格 100% 实时生效**，并支持 **JSON 皮肤一键导入/导出**与 4 种序号样式（`1 2 3` / `1. 2. 3.` / `① ② ③` / 隐藏）：

| 风格 | 结构与视觉语言 |
| :--- | :--- |
| **原生毛玻璃** | 双行通透 macOS Sequoia 液态毛玻璃 + 0.5pt 顶边玻璃高光 + 实心胶囊 |
| **灵动全胶囊** | 取消双行方框，整条做成**全圆角超级药丸**，拼音以左侧小徽章内联在同一行 |
| **机械键帽** | 浅灰/深炭凹槽底座 + 每个候选词独立 **3D 微浮雕按键块**（带底部 2.5pt 键帽厚度阴影） |
| **纸感书卷** | 宣纸米白护眼底 + **宋体衬线体（Songti SC）** + 典雅暖墨正文 |
| **紧凑极客** | 单行高密度极窄内边距 + 6px 利落小圆角 + 默认隐藏顶部拼音栏 |

---

## 核心能力一览

### 1. 不断句完整上文联系 & 长句 N-best
- **16 字不断句句内上文窗口**：未打标点断句前持续累积句内语境，并结合光标前已有文档文本做 `4→3→2→1` 反向最长词尾切分；支持**联合整词消歧**（如前文「粉红色」+ 输入 `paomotan` → **#1 泡沫痰**），遇到标点或切应用自动清零。
- **长词连句 N-best**：支持最长 10 音节整词跨度，4 字以上长句在候选栏提供多条高质量整句供一键直选，不再被 2 字短词占满。

### 2. 全场景智能纠错 & 动态自造词
- **全拼纠错**：漏键补全（`sogoushurufa→搜狗输入法`、`wexin→微信`、`dianao→电脑`、`dixuerongliangxingxiuek→低血容量性休克`）、邻键误触、韵母颠倒（`gn→ng`）、跨音节错位与多敲去重。
- **双拼支持**：小鹤 / 自然码 / 微软 / 搜狗双拼，支持双键倒序与邻键容错。
- **自动造词**：连续两次输入相同词组（最高 8 字）自动晋升为个人词典首候选词。

### 3. 日常高频细节 & 专业词库生态
- **日常直出**：网址 / 邮箱 / 路径自动半角直出、`Caps Lock` 原生大写直出、macOS 密码框（Secure Input）自动绕过、Spotlight / Raycast / Electron 光标防飞出、WPS / Word / 飞书切焦防残留、终端与远程桌面自动英文。
- **效率工具**：`, / .` 翻页、`Ctrl + .` 中英标点切换、`Ctrl + Shift + F` 词级简繁切换、声形辅助码（`li;m→李`）、句内锁词（`Shift + ←/→`）、以词定字（`[` / `]`）、`v` 模式计算器/财务大写、`u` 模式拆字、`Ctrl + Z` 撤销上屏、**完整 24 希腊字母中文音译检索**（`aerfa→α/Α`、`beita→β/Β`、`xigema→σ/Σ`、`oumiga→ω/Ω`）。
- **专业词库按需安装与一键重装更新**：支持搜狗 `.scel` / Rime `.dict.yaml` / 纯文本拖拽导入（内置多音字标准注音校准）；提供按需安装的**医学临床综合词库（1.93 万条，14 大临床学科）**与**临床药品与原研药词库（6,100 条，16 大药理分类，自动展开 `缬 xie/jie`、`吡 bi/pi`、`栓塞 se/sai` 等临床异读）**。

### 4. 成熟软件级可靠性与隐私保障
- **数据零丢失**：SQLite `PRAGMA user_version` 正式跨版本迁移框架，每次升级前自动在 `backups/` 留存无损快照（保留最近 3 份）。
- **崩溃可定位**：IMKit 与设置应用双端内置崩溃信号/异常堆栈捕获与 256 KB 轮转日志，支持一键导出**不含 `user.db` 与输入文本的脱敏诊断包 `.zip`**。
- **纯本地隐私**：纯内存可选剪贴板历史、纯本地计数输入统计、支持 iCloud / 网盘目录 CRDT 多端无冲突同步。

---

## 快捷键速查

| 快捷键 | 功能 |
| :--- | :--- |
| `Shift` | 切换中 / 英文模式（支持左右键自定义） |
| `Ctrl + .` | 切换中文标点 / 英文标点 |
| `Ctrl + Shift + F` | 切换简体中文 / 繁体中文（词级歧义转换） |
| `,` / `.` 或 `-` / `=` | 候选词上下翻页 |
| `Option + ↓` | 展开 / 收起 5×5 多行选字网格 |
| `Shift + ← / →` | 句内锁词（锁定局部词段，整句自动重算） |
| `Option + ← / →` | 拼音内移动光标改字 |
| `[` / `]` | 以词定字（选当前候选首字 / 尾字） |
| `Ctrl + Z` | 撤销上屏并恢复候选栏 |
| `v` 开头 / `u` 开头 | 计算器与财务大写（如 `v12*(3+4)`）/ 拆字查音（如 `uhuohuohuo`） |

---

## 下载安装

前往 [Releases 页面](https://github.com/krintcal/FlowIME/releases/latest) 下载对应平台安装包：

- **macOS (Apple Silicon)**：`FlowIME-macOS-arm64.pkg`（40 MB，一键安装并自动注册启用，升级完全保留个人词库与设置）或 `FlowIME-macOS-arm64.dmg`
  > 若首次打开 `.pkg` 遇到系统「无法验证开发者」提示，可在 Finder **右键 → 打开**，或在终端运行 `sudo installer -pkg ~/Downloads/FlowIME-macOS-arm64.pkg -target /`（正式签名公证配置详见 [docs/SIGNING.md](docs/SIGNING.md)）。
- **Windows (x64)**：`FlowIME-Windows-x64-Setup.exe`（Windows 11 亚克力毛玻璃 + DWM 圆角 + 高 DPI 设置）或绿色版 `FlowIME-Windows-x64-Portable.zip`

---

## 架构概览

```text
FlowIME/
├── core/                  # C++20 跨平台输入法核心（libflowime.a / flowime.dll）
│   ├── decoder.cpp        # 增量 Viterbi Beam Search、长句 N-best、联合上文消歧、漏键纠错
│   ├── lexicon.cpp        # FDICT003 16-bit 量化词典 mmap、倒排索引、多音字校准注音
│   ├── user_db.cpp        # SQLite 个人词库/双词/短语、PRAGMA user_version 自动快照迁移
│   ├── s2t.cpp / sync.cpp # 零依赖词级简繁转换 + CRDT 多端无冲突同步
│   └── tests/             # 12 项核心单测 + 125 句黄金准确率基准
├── platforms/
│   ├── macos/             # 轻量化常驻 IMKit（1.2 MB 零 SwiftUI）+ 独立 SwiftUI 设置应用
│   └── windows/           # TSF COM 输入法 + Win11 Acrylic 候选窗 + Inno Setup 打包
└── scripts/               # 一键词典编译、医学/药品词包构建与双端打包脚本
```

---

## 本地构建与打包

### macOS

```bash
# 1. 拉取雾凇拼音词库 + 3-gram ARPA 语言模型
bash scripts/fetch_open_models.sh

# 2. 编译 C++20 核心、压制 FDICT003 词典、运行 12 项核心单测并生成 .app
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
