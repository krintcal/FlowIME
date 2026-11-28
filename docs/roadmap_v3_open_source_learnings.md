# FlowIME v3.0 演进备忘方案（开源输入法精华借鉴）

本文档记录基于 **万象拼音（`rime-wanxiang`）**、**Fcitx5 / `libime`**、**仓输入法（`Hamster`）** 与 **小麦注音（`McBopomofo`）** 四大标杆开源项目的核心设计借鉴，作为 FlowIME v2.0 之后的 v3.0 规划蓝图。

## 1. 借鉴万象拼音（`rime-wanxiang`）：声形辅助码
- **目标**：在全拼/双拼末尾支持可选形码辅助码（如 `;` 引导偏旁/笔画码），零翻页直达生僻字与重码人名。
- **实现**：在 `FDICT` 新增紧凑只读辅助码表（8,105 常用字 < 100 KB），在 `LatticeDecoder` 对候选集按首/末字形码做 $O(K)$ 实时过滤重排。

## 2. 借鉴 Fcitx5 / `libime`：下一词预测与 Linux 生态直通
- **上屏后下一词预测**：直接复用 `FDICT003` 中已有的 85 万 Bigram 与个人 `user_bigrams`，新增 `predict_next_words(prev_word, top_k)`，上屏后轻量展示高频后续词联想。
- **Linux Fcitx5 Addon**：未来扩展 Linux 时将 `libflowime` C-ABI 封装为薄 Fcitx5 Addon，天然继承 Wayland/高 DPI 与全桌面兼容。

## 3. 借鉴仓输入法（`Hamster`）：iOS / Android 移动端极致交互
- **复用 23 MB `mobile.fdict`**：满足 iOS Keyboard Extension 严苛内存限制（RSS ~8–15 MB）。
- **移动端交互亮点**：按键上下划动输入数字/符号与快捷编辑、基于拼音 DAG 的触控热区动态偏移、局域网 WiFi 扫码导入词库。

## 4. 借鉴小麦注音（`McBopomofo`）：macOS 深度兼容与汉字级锁词
- **汉字级句内光标锁词**：在已解码长句中移动光标改选某个同音词并锁定，其余部分由 Trigram 自动联动重算。
- **复杂客户端专项加固**：Vim / 终端按 `Esc` 自动切英文、Electron / JetBrains / Chrome 的 `markedText` 与光标坐标精细兼容表。

## 优先级排期
1. **P0**：上屏后下一词预测 + Vim/终端 `Esc` 自动切英文
2. **P1**：可选声形辅助码 + 长句汉字级光标锁词重算
3. **P2**：iOS 键盘扩展（复用 23 MB `mobile.fdict` + 划动键盘 + iCloud CRDT 同步）
