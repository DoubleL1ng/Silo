# Silo 本地构建与打包

当前版本由 `CMakeLists.txt` 的 `project(Silo VERSION ...)` 唯一维护；应用关于页与 Windows 文件版本信息从同一来源生成。当前工作版本为 2.1.0，不代表已经发布。

## 本地构建

使用 Windows x64、Qt 6.10.2 MSVC x64 kit、匹配的 Visual Studio x64 工具集、CMake 3.21+ 和 Ninja。在 x64 开发者命令行中设置 Qt kit 路径，然后执行：

```bat
set QT_ROOT=D:\Qt\6.10.2\msvc2022_64
build-release.cmd
```

构建和部署输出为 `build/release`。也可以手工执行：

```bat
cmake --preset windows-release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release
cmake --build --preset windows-release --parallel 4
"%QT_ROOT%\bin\windeployqt.exe" --release --no-translations build\release\Silo.exe
```

本轮专用目录为 `build/release-2.1`；不要删除旧构建目录，也不要替用户结束正在运行的 Silo。若输出文件被占用，换一个构建目录，或由用户自行关闭对应实例。

## 分发前

保留 `windeployqt` 生成的 Qt 库、平台插件、图像格式插件、SVG 和所需运行库，不要只复制一个 exe。Qt 6.10 不支持 Windows 7；框架 Windows 基线为 Windows 10 1809+ / Windows 11。正式分发前仍应在目标 Windows 设备进行原生界面与运行依赖走查。

目标设备缺少 MSVC 运行库时，可使用输出目录中的 `vc_redist.x64.exe` 安装所需运行库；本轮未自动运行安装程序。

可以压缩完整输出目录，文件名使用 CMake 中的实际版本，例如 `Silo_2.1.0_windows_x64.zip`。此步骤不需要修改用户历史目录，也不将开发时的合成检查数据、日志或临时文件纳入分发。

`--self-check` 和 `--ui-check` 是本地隔离检查入口，不代表安装器或首次运行向导。自检写临时数据需要可执行文件目录可写；常规程序数据位置不随可执行文件改变。

## 发布边界

本轮仅生成本地可运行产物，不自动推送、创建标签、上传 Release、签名或选择许可证。数字签名、安装器、自动更新和干净设备验收在正式发布需求中另行处理。
