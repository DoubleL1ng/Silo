# Silo 本地构建与打包

版本号由 `CMakeLists.txt` 的 `project(Silo VERSION ...)` 维护。应用关于页和 Windows 文件属性使用同一版本号。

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

发布时使用独立的空目录收集运行文件。若构建输出正在使用，可指定其他构建目录。

## 分发前

保留 `windeployqt` 生成的 Qt 库、平台插件、图像格式插件、SVG 和所需运行库，不要只复制一个 exe。Qt 6.10 不支持 Windows 7；框架 Windows 基线为 Windows 10 1809+ / Windows 11。正式分发前仍应在目标 Windows 设备进行原生界面与运行依赖走查。

2.3.0 发布包使用与构建工具集配套的 x64 MSVC 运行库 DLL，与程序放在同一目录。

将包含程序、运行库与 Qt 插件的 `Silo` 文件夹压缩为 `Silo-2.3.0-windows-x64.zip`。不要压缩整个 CMake 构建目录。排除自检数据、日志、源文件和本地历史归档。用 `Get-FileHash -Algorithm SHA256` 生成校验值，并核对发行说明。

`--self-check` 和 `--ui-check` 是本地隔离检查入口，不代表安装器或首次运行向导。自检写临时数据需要可执行文件目录可写；常规程序数据位置不随可执行文件改变。

## 发布

在 GitHub Releases 选择与构建对应的提交，使用 `v2.3.0` 形式的标签，附上程序 ZIP 和对应校验文件。发行说明见 [2.3.0](RELEASE_NOTES_2.3.0.md)。
