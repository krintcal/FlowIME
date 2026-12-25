<div align="center">

<img src="platforms/macos/Resources/AppIcon_1024.png" width="96" height="96" alt="FlowIME Icon" />

# FlowIME · 流光拼音

**现代跨平台开源中文输入法 · C++20 共核 · 原生 macOS & Windows**

*262 万中华大词库 · 120 万联合概率 Bigram · 0.34 ms 极速离线解码 · 6 套结构级视觉风格 · 100% 隐私零上报*

<p>
  <a href="https://github.com/krintcal/FlowIME/releases">
    <img src="https://img.shields.io/github/v/release/krintcal/FlowIME?include_prereleases&style=for-the-badge&color=07C160&label=Release" alt="Release" />
  </a>
  <a href="https://github.com/krintcal/FlowIME/actions">
    <img src="https://img.shields.io/github/actions/workflow/status/krintcal/FlowIME/release.yml?style=for-the-badge&label=CI%20Build" alt="CI Build" />
  </a>
  <img src="https://img.shields.io/badge/Platform-macOS%20arm64%20%7C%20Windows%20x64-0A84FF?style=for-the-badge" alt="Platform" />
  <img src="https://img.shields.io/badge/Lexicon-2.63M%20Entries-F59E0B?style=for-the-badge" alt="Lexicon" />
  <img src="https://img.shields.io/badge/1114--Case%20Top--1-95.0%25-10B981?style=for-the-badge" alt="Accuracy" />
  <img src="https://img.shields.io/badge/P50%20Latency-0.31%20ms-8B5CF6?style=for-the-badge" alt="Latency" />
  <img src="https://img.shields.io/badge/Privacy-100%25%20Offline-6366F1?style=for-the-badge" alt="Privacy" />
</p>

<p>
  <a href="https://github.com/krintcal/FlowIME/releases/latest"><strong>⬇️ 下载最新安装包</strong></a>
  &nbsp;·&nbsp;
  <a href="#实测性能与-1114-例极限压测">📊 实测基准</a>
  &nbsp;·&nbsp;
  <a href="#视觉风格与外观-diy">🎨 6 套视觉风格</a>
  &nbsp;·&nbsp;
  <a href="#核心能力一览">⚡️ 核心能力</a>
  &nbsp;·&nbsp;
  <a href="#快捷键速查">⌨️ 快捷键</a>
  &nbsp;·&nbsp;
  <a href="#本地构建与打包">🛠️ 本地构建</a>
  &nbsp;·&nbsp;
  <a href="docs/SIGNING.md">🔐 签名公证</a>
</p>

</div>

---

## 为什么选择 FlowIME？

| 维度 | 实测指标 | 工程实现 |
| :--- | :--- | :--- |
| **中华大词库覆盖** | **262.7 万去重词条**<br>**2.8 万+ 全量 GBK / CJK Ext-A~G 单字** | 三层融合架构：**雾凇（8105/base/ext）+ 万象（51K 大字集/155 万现代词/地名/多音）+ Tencent 补遗**，按层严格权重隔离不打架 |
| **1,114 例压测准确率** | **冷库：Top-1 95.0% · Top-3 98.7% · Top-5 98.9%**<br>**30 天暖库：Top-1 94.9% · Top-3 98.7%** | A\* 启发式优先队列 + 切片式 2/3-gram LM + 不断句 16 字完整上文联系 + 严格负对数概率防暖库污染 |
| **极速解码与低内存** | **平均 0.42 ms · P50 0.31 ms · P99 1.56 ms**<br>**常驻脏内存仅 ~5.1 MB** | C++20 增量 Lattice 缓存 + L1 扁平哈希表 + 无锁系统词库访问 + `FDICT003` 只读 `mmap(MADV_RANDOM)` |
| **隐私与工程稳定性** | **100% 本地离线 · 零静默联网** | 跨版本 SQLite 自动快照迁移（`PRAGMA user_version`）、本地崩溃堆栈捕获、一键导出脱敏诊断包 `.zip` |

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
  <br /><sub><b>原生 macOS 偏好设置</b>（独立进程按需启动 · 首次 10 秒 4 步引导 · 实时外观预览、词库管理与打字演练）</sub>
</p>

---

## 实测性能与 1,114 例极限压测

内置 **13 项核心单元测试** 与 **1,114 例 9 大类极限压测套件**（`core/tests/bench_mega_stress.cpp`，涵盖冷库与模拟 30 天高频打字后的暖库回归）：

| 压测维度 | 样本数 | Top-1 | Top-3 | Top-5 |
| :--- | :---: | :---: | :---: | :---: |
| 日常高频词句 | 307 | **97.7%** | **100.0%** | **100.0%** |
| 专业词库防劫持 | 204 | **96.6%** | **100.0%** | **100.0%** |
| 易劈音精准切分 | 165 | **97.0%** | **98.2%** | **98.8%** |
| 上文语境防误伤 | 154 | **100.0%** | **100.0%** | **100.0%** |
| 医学长词与强纠错 | 110 | **93.6%** | **98.2%** | **98.2%** |
| 手误纠错（漏键/邻键/颠倒） | 41 | **90.2%** | **95.1%** | **95.1%** |
| 简拼与全拼混拼 | 62 | **72.6%** | **95.2%** | **96.8%** |
| 整句长句（含 10 音节术语） | 55 | **87.3%** | **94.5%** | **94.5%** |
| 中英混输 | 16 | **87.5%** | **93.8%** | **93.8%** |
| **总计（冷库 / 30 天暖库）** | **1,114** | **95.0% / 94.9%** | **98.7% / 98.7%** | **98.9% / 98.9%** |

> 增量按键解码耗时（1,344 次逐键基准）：**`avg = 0.42 ms` · `P50 = 0.31 ms` · `P99 = 1.56 ms`**。

---

## 视觉风格与外观 DIY

「视觉风格」专注**骨架、造型、材质与字体差异**，「主题色」（5 套经典配色 + 自定义取色器）对**全部风格 100% 实时生效**，并支持 **JSON 皮肤一键导入/导出**与 4 种序号样式（`1 2 3` / `1. 2. 3.` / `① ② ③` / 隐藏）：

| 风格 | 结构与视觉语言 |
| :--- | :--- |
| **原生毛玻璃** | 双行通透 macOS 液态毛玻璃 + 0.5pt 顶边玻璃高光 + 实心胶囊 |
| **灵动全胶囊** | 取消双行方框，整条做成**全圆角超级药丸**，拼音以左侧小徽章内联在同一行 |
| **机械键帽** | 浅灰/深炭凹槽底座 + 每个候选词独立 **3D 微浮雕按键块**（带底部 2.5pt 键帽厚度阴影） |
| **纸感书卷** | 宣纸米白护眼底 + **宋体衬线体（Songti SC）** + 典雅暖墨正文 |
| **Claude 暖纸** | 暖象牙底 `#faf9f5` / 暖炭黑 `#181715` + `1px` 暖细描边 + **陶土珊瑚橙 `#cc785c`** 胶囊 + 常规字重衬线 |
| **紧凑极客** | 单行高密度极窄内边距 + 6px 利落小圆角 + 默认隐藏顶部拼音栏 |

---

## 核心能力一览

### 1. 三层中华大词库 & 专业词包生态
- **262.7 万桌面全量基础库**：雾凇核心词频骨架 + 万象全量 GBK/Ext-A~G 大字集与现代高频词/地名/多音词 + Tencent 四字成语补遗（如 `查缺补漏`、`拭子` 随手直出；单音节精确检索放宽至 `512` 条，生僻字配合 `;偏旁` 永不缺字）。移动端仍保留 `23 MB` 精简档位。
- **按需扩展词库 & 拖拽导入**：支持搜狗 `.scel` / Rime `.dict.yaml` / 纯文本拖拽导入与一键打开词库文件夹；内置按需安装的 **9.9 万条统一医学临床综合词库**（全科医学、临床新药、多音字展开与五本核心教材高频词）与 **临床药品与原研药词库（6,100 条）**，支持一键重装更新且免重启热加载。

### 2. A\* 启发式解码 · 强纠错 · 混合简拼
- **全拼 + 简拼 + 错别字并发容错**：支持 6~10 音节长术语混合简拼与纠错（如 `chaosehngxindongt → 超声心动图`、`gjtlxbxuejiancha → 宫颈脱落细胞学检查`、`manxingzusexingfeib → 慢性阻塞性肺病`、`jintianxiaw → 今天下午`、`weixingshurifa → 微信输入法`）。
- **不断句完整上文联系**：16 字句内语境窗口 + 光标前文档文本反向最长切分，支持联合整词消歧（如前文「粉红色」+ `paomotan` → **#1 泡沫痰**）。
- **30 天暖库防污染 & 个人习惯记忆**：单字/纯简拼整串（`l → 了`、`d → 打`、`mm → 明明`）采用无饱和对数加权，真正记住个人高频习惯；子串与非字典误触词严格负对数约束，彻底杜绝用久变笨；支持 **3 步滑动自动造词**（分字打 2 遍如 `峰+压+差` 自动记住 `峰压差`）。

### 3. macOS 原生手感 & 效率工具
- **对齐 macOS 原生中英与大小写切换**（默认开启，设置可切换回 `Shift` 切中英）：声明 `TICapsLockLanguageSwitchCapable`，配合系统短按 `Caps Lock` 切 ABC、长按亮灯直出大写并即时收起候选窗；未组词时 `Shift + 字母` 直出大写，消除双层中英状态冲突。
- **全套效率工具**：`← / →` 预编辑区光标编辑、`, / .` 翻页、`Ctrl + .` 中英标点、`Ctrl + Shift + F` 词级简繁切换、声形辅助码（`li;m → 李`）、句内锁词（`Shift + ←/→`）、以词定字（`[` / `]`）、`v` 模式计算器/财务大写、`u` 模式拆字、`Ctrl + Z` 撤销上屏、完整 24 希腊字母中文音译（`aerfa → α/Α`）、双拼支持（小鹤 / 自然码 / 微软 / 搜狗）。

---

## 快捷键速查

| 快捷键 | 功能 |
| :--- | :--- |
| `⇪ Caps Lock`（macOS 默认） | 短按切换中 / 英文（系统 ABC），长按开启大写锁定（可在设置改回 `Shift` 切换） |
| `Ctrl + .` | 切换中文标点 / 英文标点 |
| `Ctrl + Shift + F` | 切换简体中文 / 繁体中文（词级歧义转换） |
| `,` / `.` 或 `-` / `=` | 候选词上下翻页 |
| `←` / `→` | 拼音预编辑区内移动光标修改 |
| `Option + ↓` | 展开 / 收起 5×5 多行选字网格 |
| `Shift + ← / →` | 句内锁词（锁定局部词段，整句自动重算） |
| `[` / `]` | 以词定字（选当前候选首字 / 尾字） |
| `Ctrl + Z` | 撤销上屏并恢复候选栏 |
| `v` 开头 / `u` 开头 | 计算器与财务大写（如 `v12*(3+4)`）/ 拆字查音（如 `uhuohuohuo`） |

---

## 下载安装

前往 [Releases 页面](https://github.com/krintcal/FlowIME/releases/latest) 下载对应平台安装包：

- **macOS (Apple Silicon)**：`FlowIME-macOS-arm64.pkg`（一键安装并自动注册启用，升级完全保留个人词库与设置）或 `FlowIME-macOS-arm64.dmg`
  > 若首次打开 `.pkg` 遇到系统「无法验证开发者」提示，可在 Finder **右键 → 打开**，或在终端运行 `sudo installer -pkg ~/Downloads/FlowIME-macOS-arm64.pkg -target /`（正式签名公证配置详见 [docs/SIGNING.md](docs/SIGNING.md)）。
- **Windows (x64)**：`FlowIME-Windows-x64-Setup.exe`（Direct2D + DirectWrite 逐像素渲染候选窗、现代 WebView2 设置中心、6 套视觉风格、多屏高 DPI 与自定义数据目录）或绿色版 `FlowIME-Windows-x64-Portable.zip`

---

## 架构概览

```text
FlowIME/
├── core/                  # C++20 跨平台输入法核心（libflowime.a / flowime.dll）
│   ├── decoder.cpp        # A* 优先队列、增量 Viterbi Beam Search、长句 N-best、暖库防污染
│   ├── pinyin.cpp         # L1 FlatU64Set、全/双拼 DAG、邻键/漏键/颠倒纠错
│   ├── lexicon.cpp        # FDICT003 16-bit 量化词典 mmap、切片式 2/3-gram LM、倒排索引
│   ├── user_db.cpp        # SQLite 个人词库/双词/短语、PRAGMA user_version 自动快照迁移
│   ├── s2t.cpp / sync.cpp # 零依赖词级简繁转换 + CRDT 多端无冲突同步
│   └── tests/             # 13 项核心单测 + 1,114 例冷/暖双库极限压测基准
├── platforms/
│   ├── macos/             # 轻量化常驻 IMKit（零 SwiftUI）+ 独立 SwiftUI 设置应用
│   └── windows/           # TSF COM 输入法 + Win11 Acrylic 候选窗 + Inno Setup 打包
├── data/packs/            # 按需扩展词包（9.9 万条医学临床综合词库 / 6,100 条临床药品词库）
└── scripts/               # 开源词库拉取、FDICT003 词典编译与双端打包脚本
```

---

## 本地构建与打包

### macOS

```bash
# 1. 拉取雾凇 + 万象开源词库 & 3-gram ARPA 语言模型
bash scripts/fetch_open_models.sh

# 2. 编译 C++20 核心、压制 262 万词条 FDICT003 词典、运行 13 项单测并生成 .app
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
.\build-win\Release\dict_compiler.exe build-full --profile desktop --rime-dir data\external\rime-ice --wanxiang-dir data\external\wanxiang --extra-entries data\base_entries.tsv --extra-english data\base_english.tsv --arpa data\external\lm\lm_sc.arpa --out build-win\data\base.fdict
.\build-win\Release\test_core.exe build-win\data data\sample_import_tech.txt
```
