# FlowIME `v0.2.0-beta`

一款面向**多端通用架构**设计的现代中文输入法，基于 **C++20 + 纯 C-ABI** 跨平台核心，现已提供 **macOS（IMKit + AppKit/CALayer + SwiftUI）** 与 **Windows（TSF COM + Win32 原生设置面板 + Inno Setup）** 双端工程与自动化打包发布流水线。

## 核心能力亮点

- **187 万中文词条 + 140 万 Bigram/Trigram 3-gram 语言模型**：基于 `FDICT003` SoA 16-bit 量化与零拷贝 `mmap`（桌面版 136 MB，移动端精简档位仅 **23 MB**），187w 词库下实测 **P99 延迟 < 2.8 ms**。
- **句中中英混输 + 智能自动纠错**：支持 `woyongmacoskaifapython → 我用 macOS 开发 Python`、韵母颠倒（`gn→ng`）、跨音节错位（`wexiin → 微信`、`niaho → 你好`）、误连击去重（`wweixin → 微信`）与 QWERTY 物理邻键容错（`weixim → 微信`）。
- **微信风高帧率 macOS 外壳**：无焦点抢占 `NSPanel` 磨砂候选窗、`CASpringAnimation` 滑动高亮胶囊、**5×5 多行候选网格**、`AXUIElement` 复杂应用光标兜底、右键置顶/屏蔽、自定义任意 RGB 取色器。
- **多格式词库录入与热加载**：支持拖拽导入搜狗细胞词库（`.scel`）、Rime（`.dict.yaml`）、TSV/CSV 与纯中文术语表（内置 G2P 自动注音），编译为独立 `.fpack` 零停顿热挂载。
- **多端 CRDT 无冲突同步 & 高阶能力**：内置 iCloud Drive / 本地同步目录 CRDT 增量双向同步、纯内存隐私剪贴板历史（默认关闭、`jqb` 呼出）、`v` 模式计算器/财务大写、`u` 模式拆字、以词定字、`Ctrl+Z` 撤销上屏与 `IReranker` CoreML/ANE 端侧重排接口。

## macOS 本地构建与打包

```bash
# 1. 拉取 30w+ 雾凇拼音大词库 + Fcitx 3-gram ARPA 语言模型
bash scripts/fetch_open_models.sh

# 2. 编译 C++20 核心、压制 FDICT003 桌面/移动端词典、跑全量测试并生成 .app
bash scripts/build.sh

# 3. 打包标准 macOS 安装包（dist/FlowIME-macOS-arm64.pkg 与 .dmg）
bash scripts/package_macos.sh
```

打开可视化设置面板与实时演练场：

```bash
open build/app/FlowIME.app
```

## Windows 构建与打包（MSVC + CMake + Inno Setup）

```powershell
cmake -B build-win -A x64
cmake --build build-win --config Release --parallel
iscc platforms/windows/installer/FlowIME.iss
```

## GitHub Actions 双端自动构建与发布

推送代码到 `main` 或打版本标签（例如 `git tag v0.2.0-beta && git push --tags`）后，[.github/workflows/release.yml](.github/workflows/release.yml) 会自动在 `macos-14` 与 `windows-latest` 上并行编译、跑完所有核心单测，并产出一键安装包：
- **macOS**：`FlowIME-macOS-arm64.pkg` + `FlowIME-macOS-arm64.dmg` + `mobile.fdict`
- **Windows**：`FlowIME-Windows-x64-Setup.exe` + `FlowIME-Windows-x64-Portable.zip`
