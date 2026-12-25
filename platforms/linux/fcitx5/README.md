# FlowIME Linux Fcitx5 Addon (`fcitx5-flowime`)

以极薄一层 Fcitx5 插件（`fcitx::InputMethodEngineV2`）封装 C++20 `libflowime` 核心，自动继承 Fcitx5 原生 Wayland、X11、HiDPI 与全部桌面皮肤生态。

## 依赖安装
- **Ubuntu / Debian**:
  ```bash
  sudo apt install cmake ninja-build g++ libfcitx5core-dev libsqlite3-dev
  ```
- **Arch Linux**:
  ```bash
  sudo pacman -S cmake ninja gcc fcitx5 sqlite
  ```

## 编译与安装
```bash
cmake -S platforms/linux/fcitx5 -B build-fcitx5 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-fcitx5
sudo cmake --install build-fcitx5

# 将编好的桌面词库放入数据目录
mkdir -p ~/.local/share/flowime/data
cp build/data/base.fdict ~/.local/share/flowime/data/base.fdict
```

安装完成后重启 `fcitx5 -r`，在 `fcitx5-configtool` 中添加 **「流光拼音 (FlowIME)」** 即可。
