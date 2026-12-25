# FlowIME iOS（Keyboard Extension + Host App）

复用同一套 C++20 `libflowime` 核心与 23 MB 裁剪版 `mobile.fdict`（零拷贝 `mmap`，Keyboard Extension 峰值内存控制在 ~15 MB 内）。

## 核心特性
- **纯 UIKit 低内存键盘扩展**：规避 SwiftUI 在 Extension 中的额外内存开销，安全运行于 iOS 48 MB 严格沙盒限额下。
- **按键上滑输入数字与中文标点**：第一行上滑 `1–0`，第二、三行上滑常用标点符号。
- **拼音 DAG 触控热区动态偏移**：每次按键后调用 `flow_engine_predict_next_keys()` 获取下个字母概率分布，在视觉键位不变的前提下动态扩大高概率后续字母的有效命中半径（如输入 `zh` 后扩大 `a/e/i/o/u` 热区）。
- **App Group + iCloud Drive CRDT 多端同步**：与 macOS / Windows 端双向增量合并个人词库、短语与删除墓碑。

## 构建步骤（需完整 Xcode + XcodeGen）
```bash
# 1. 先在仓库根目录编译 mobile.fdict（若尚未生成）
bash scripts/build.sh
cp build/data/mobile.fdict platforms/ios/FlowIMEKeyboard/mobile.fdict

# 2. 生成 Xcode 工程并打开
cd platforms/ios
xcodegen generate
open FlowIMEiOS.xcodeproj
```
