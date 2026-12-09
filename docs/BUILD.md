# PsMC 编译教程

本文从零开始，讲清楚怎么把 PsMC 编译成 `PsMC.exe`。三种方式任选一种：

| 方式 | 适合谁 | 命令 |
| --- | --- | --- |
| [一、build.bat 一键编译](#一方式一buildbat-一键编译推荐) | 大多数人 | 双击 `build.bat` |
| [二、CMake](#二方式二cmake) | 习惯 CMake / 要接入 IDE | `cmake --build` |
| [三、手动 cl](#三方式三手动-cl命令) | vcvars 不可用、CI、排错 | 一条 `cl` 命令 |

---

## 0. 环境要求

| 项目 | 要求 |
| --- | --- |
| 操作系统 | Windows 10 / 11，x64（不支持 ARM64、不支持 32 位） |
| 编译器 | Visual Studio 2019 / 2022 / 2026 的 **MSVC v142 / v143 / v145**，需勾选「使用 C++ 的桌面开发」 |
| Windows SDK | 10.0.19041 或更高（本项目在 `10.0.26100.0` 上验证） |
| C++ 标准 | C++17（`/std:c++17`） |
| 第三方依赖 | **无**。不需要 vcpkg / NuGet / Qt / .NET，只链接系统库 |

> 只支持 MSVC。代码里用了 `<windows.h>`、Direct2D、DirectWrite、WinHTTP 和 `#pragma comment(lib, ...)`，
> MinGW / clang-cl 未做验证。

### 安装 Visual Studio（已装可跳过）

1. 下载 [Visual Studio Community 安装程序](https://visualstudio.microsoft.com/zh-hans/downloads/)。
2. 在「工作负载」里勾选 **使用 C++ 的桌面开发**（Desktop development with C++）。
3. 右侧「安装详细信息」确认包含：
   - MSVC v143 - VS 2022 C++ x64/x86 生成工具
   - Windows 10/11 SDK
4. 安装完成后**不需要**额外配置环境变量，`build.bat` 会自己找。

---

## 一、方式一：build.bat 一键编译（推荐）

在仓库根目录（`CMakeLists.txt` 所在目录）执行：

```bat
build.bat
```

成功时最后一行输出：

```
[OK] build\PsMC.exe
```

产物：`build\PsMC.exe`，单文件，约 600 KB，静态链接 CRT，**目标机器不需要装 VC++ 运行库**。

### build.bat 做了什么

1. 依次扫描三个常见安装位置，找 `VC\Auxiliary\Build\vcvars64.bat`：
   - `D:\Program Files\Microsoft Visual Studio`
   - `C:\Program Files\Microsoft Visual Studio`
   - `C:\Program Files (x86)\Microsoft Visual Studio`
2. 调用 `vcvars64.bat` 初始化环境；**如果这一步失败**（例如被安全软件拦截 `reg.exe`），脚本会继续往下走，
   因为它同时手动拼好了 `INCLUDE` / `LIB` / `PATH`，不依赖 vcvars。
3. 用最高版本的 MSVC 工具集和最新 Windows SDK 编译 `src\*.cpp` 九个源文件。
4. 链接成 `build\PsMC.exe`，失败时以退出码 1 结束并打印 `[FAILED]`。

### 验证编译结果

```bat
build\PsMC.exe
```

窗口应当出现。也可以用命令行参数直接跳到指定页面，方便排查渲染问题：

```bat
build\PsMC.exe --page 0    :: 启动页
build\PsMC.exe --page 1    :: 版本页
build\PsMC.exe --offline   :: 直接弹出离线登录浮层
```

---

## 二、方式二：CMake

需要 CMake 3.20+ 与上面的 MSVC。

```bat
cmake -B build_cmake -G "Visual Studio 17 2022" -A x64
cmake --build build_cmake --config Release
```

VS 2019 把生成器换成 `"Visual Studio 16 2019"`，VS 2026 用 `"Visual Studio 18 2026"`。
产物在 `build_cmake\Release\PsMC.exe`。

`CMakeLists.txt` 里已经写好：C++17、`/MT` 静态 CRT、`/utf-8`、`/SUBSYSTEM:WINDOWS`、全部系统库。
不需要额外传参数。

---

## 三、方式三：手动 cl 命令

适用于 `vcvars64.bat` 跑不起来、或要写 CI 脚本的情况。把下面几行里的**版本号换成你机器上的实际目录**，
然后保存为 `build_manual.bat`（**务必用 CRLF 换行**）在仓库根目录运行。

```bat
@echo off
setlocal

rem ===== 1. 指向你机器上的 MSVC 工具集（版本号看目录名）=====
set "MSVC=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.44.35207"

rem ===== 2. 指向 Windows SDK =====
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.26100.0"

rem ===== 3. 手工拼出编译环境 =====
set "INCLUDE=%MSVC%\include;%SDK%\Include\%SDKVER%\ucrt;%SDK%\Include\%SDKVER%\um;%SDK%\Include\%SDKVER%\shared;%SDK%\Include\%SDKVER%\winrt"
set "LIB=%MSVC%\lib\x64;%SDK%\Lib\%SDKVER%\ucrt\x64;%SDK%\Lib\%SDKVER%\um\x64"
set "PATH=%MSVC%\bin\Hostx64\x64;%PATH%"

rem ===== 4. 编译 =====
if not exist build mkdir build
cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /utf-8 ^
   /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
   src\util.cpp src\json.cpp src\zip.cpp src\net.cpp src\auth.cpp src\mc.cpp src\modrinth.cpp src\ui.cpp src\app.cpp ^
   /Fo:build\ /Fe:build\PsMC.exe ^
   /link /SUBSYSTEM:WINDOWS /INCREMENTAL:NO ^
   user32.lib gdi32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib uuid.lib ^
   d2d1.lib d3d11.lib dxgi.lib dwrite.lib winhttp.lib windowscodecs.lib dwmapi.lib comdlg32.lib

if errorlevel 1 (echo [FAILED] & exit /b 1)
echo [OK] build\PsMC.exe
```

### 参数逐条说明

| 参数 | 作用 | 能不能改 |
| --- | --- | --- |
| `/std:c++17` | C++17 标准 | 不能，代码用了 `std::filesystem` 之外的新语法 |
| `/MT` | 静态链接 CRT | 建议保留，这样分发不用带 VC++ 运行库 |
| `/utf-8` | 源码按 UTF-8 解析 | **必须**，源码里有中文字符串，去掉会乱码或报 C4819 |
| `/DUNICODE /D_UNICODE` | 走宽字符 API | 必须 |
| `/D_WIN32_WINNT=0x0A00` | 声明目标为 Win10+ | 建议保留 |
| `/DNOMINMAX` | 禁用 `min`/`max` 宏 | 必须，否则和 `<algorithm>` 冲突 |
| `/O2` | 优化 | 可改 `/Od` 调试 |
| `/link /SUBSYSTEM:WINDOWS` | 窗口程序（无控制台） | 调试时可改成 `CONSOLE` 看输出 |

---

## 四、编译开发自测工具（可选）

`tools\` 下是开发期用的小程序，不参与主程序编译，按需单独编：

```bat
rem 截图工具（抓取 PsMC 窗口存 BMP）
cl /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /DUNICODE /D_UNICODE ^
   tools\shot.cpp /Fe:build\shot.exe /link /SUBSYSTEM:CONSOLE user32.lib gdi32.lib

rem 启动参数打印（配合 PSMC_DRYRUN=1 检查拼出来的命令行）
cl /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DNOMINMAX ^
   tools\test_launch.cpp src\util.cpp src\json.cpp src\zip.cpp src\net.cpp src\auth.cpp src\mc.cpp ^
   /Fo:build\obj\ /Fe:build\test_launch.exe /link /SUBSYSTEM:CONSOLE winhttp.lib shell32.lib
```

用法示例：

```bat
set PSMC_DRYRUN=1
build\test_launch.exe "C:\Users\你\AppData\Roaming\.minecraft" 1.21.4 Steve
```

它会打印 `launch ok=1`，并把完整命令行写入 `build\cmd.txt`，可以直接检查 `--username`、`--uuid`、
`--classpath` 是否正确。

> `/Fo:` 指向**多个源文件**时必须写成目录形式（以反斜杠结尾），例如 `/Fo:build\obj\`；
> 写成 `/Fo:build\obj` 会报 `D8036: 不允许有多个源文件`。

---

## 五、常见问题

### C1083: 无法打开包括文件: "windows.h"

`INCLUDE` 没设全。Windows SDK 的头文件分散在 `ucrt`、`um`、`shared`、`winrt` 四个子目录，少一个就会报这个错。
用 `build.bat` 或本文第三节的完整 `INCLUDE` 设置。

### LNK1104: 无法打开文件 "d2d1.lib" / LNK2019: 无法解析的外部符号

`LIB` 少了 `%SDK%\Lib\<版本>\um\x64` 或 `%SDK%\Lib\<版本>\ucrt\x64`。
另外链接库列表必须包含 `d2d1 / d3d11 / dxgi / dwrite / winhttp / windowscodecs / dwmapi / comdlg32`，
缺 `comdlg32.lib` 会报 `CoCreateInstance` 相关的 `IFileOpenDialog` 未解析。

### 'cl' 不是内部或外部命令

`PATH` 里没有 MSVC 的 `bin\Hostx64\x64`。要么用 `build.bat`，要么手动加进 `PATH`。

### build.bat 输出一堆乱码，提示"不是内部或外部命令"

文件被编辑器改成了 **LF 换行**。cmd 只认 CRLF，用 VS Code 右下角切到 `CRLF` 再保存：

```bash
sed -i 's/$/\r/' build.bat
```

### 中文变成乱码，或报 C4819

两个原因，一起解决：
1. 源文件必须是 **UTF-8（无 BOM 也可）** 保存；
2. 编译参数必须带 `/utf-8`。

### 编译成功但双击没反应 / 立刻退出

1. 用 `--page 0` 从命令行启动，看是否有退出码；
2. 确认系统是 Win10 1809+（Direct2D 1.1 和 `ID2D1DeviceContext` 需要）；
3. 显卡驱动异常时 D3D11 设备创建会失败，先更新显卡驱动。

### vcvars64.bat 执行失败

如果看到 `reg.exe 被安全策略拦截` 之类的提示，说明环境初始化被拦了。
`build.bat` 不依赖 vcvars 的返回结果（它自己设了 `INCLUDE/LIB/PATH`），一般仍能编译成功。
若确实失败，用第三节的手动 `cl` 命令。

### 下载游戏很慢 / 卡在某一步

跟编译无关，是网络问题。设置页把下载源切到 **BMCLAPI 镜像**；如果机器上配了失效的 HTTP 代理，
清掉 `HTTP_PROXY` / `HTTPS_PROXY` 环境变量再试。

---

## 六、产物与分发

| 文件 | 说明 |
| --- | --- |
| `build\PsMC.exe` | 主程序，唯一需要分发的文件 |
| `config.ini` | 首次运行后生成在 exe 同目录，记录游戏目录 / Java / 内存 / 账户 |
| `.minecraft\` | 默认游戏目录（exe 同目录），可在设置里改 |

分发时只需要拷 `PsMC.exe`。目标机器要求：Windows 10/11 x64，装有可用的 Java（17+ 建议，1.20.5 之后需要 21+）。
Java 可以用启动器设置页的「检测」自动查找，也可以手填 `java.exe` 路径。

编译耗时参考（4 核以上、SSD）：全量编译约 20–40 秒，`/O2` 下产物约 600 KB。
