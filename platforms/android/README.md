# FlowIME Android（JNI + NDK + InputMethodService）

复用同一套 C++20 `libflowime` 核心与 23 MB `mobile.fdict`（零拷贝 `mmap`）。

## 构建步骤（需 Android Studio / Gradle + NDK）
```bash
# 1. 将 mobile.fdict 拷贝至 Android assets 目录
mkdir -p platforms/android/app/src/main/assets
cp build/data/mobile.fdict platforms/android/app/src/main/assets/mobile.fdict

# 2. 使用 Gradle 编译 Debug APK
cd platforms/android
gradle assembleDebug
```
