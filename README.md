# PsMC — 纯 C++ Minecraft 启动器

一个只有源文件、没有第三方库依赖的 Windows Minecraft 启动器：**Win32 + Direct3D 11 + Direct2D + DirectWrite + WinHTTP**，
界面为深色纯色底 +「液态玻璃」质感卡片，功能覆盖 **下载游戏 / 下载 MOD / 启动游戏 / 微软正版登录**。

> 全部代码为 C++17，编译产物是单个 `PsMC.exe`（静态链接 CRT，无运行时依赖，无需 .NET / Electron / Qt）。

---

## 功能

| 模块 | 说明 |
| --- | --- |
| 启动游戏 | 读取版本 JSON（支持 `inheritsFrom` 继承）、拼装 JVM 参数与游戏参数、捕获游戏日志到界面 |
| 下载游戏 | 从 Mojang 清单拉取版本 → 下载 client.jar、libraries、natives、asset index、全部资源对象（多线程） |
| 下载 MOD | 接入 Modrinth 搜索（按游戏版本 + Fabric/Forge/NeoForge 过滤），下载后写入 `mods/` |
| 正版登录 | 微软 OAuth 设备码流程 → Xbox Live → XSTS → Minecraft 服务，取得**显示名称**与 UUID |
| 离线账户 | 按 `OfflinePlayer:<名字>` 计算 MD5 生成离线 UUID |
| 设置 | 游戏目录、Java 路径（自动探测）、内存分配、额外 JVM 参数、下载源（官方 / BMCLAPI 镜像） |

## 界面

- 纯色深色底（`#0A0D13`），卡片为半透明白 + 1px 高光描边 + 浮起阴影，构成「液态玻璃」观感
- 自绘无边框窗口：顶部可拖拽、四边可缩放、右上角最小化/最大化/关闭
- 图标使用 Segoe MDL2 Assets 字形；中文字体 Microsoft YaHei UI
- 60FPS 定时重绘，悬停/选中都有平滑过渡动画

## 构建

**方式一（推荐，一键脚本）**

```bat
build.bat
```

脚本会自动定位 Visual Studio（2019/2022/2026 均可）与 Windows SDK，输出 `build\PsMC.exe`。

**方式二（CMake）**

```bat
cmake -B build_cmake -G "Visual Studio 17 2022" -A x64
cmake --build build_cmake --config Release
```

## 使用

1. 双击 `build\PsMC.exe`
2. 「设置」里确认 **游戏目录**（默认 `exe 所在目录\.minecraft`）与 **Java**（点“检测”自动找，找不到就手动填 `java.exe`）
3. 「版本」页搜索并下载版本（国内建议用 BMCLAPI 镜像）
4. 「启动」页点「启动游戏」
5. 想用正版账号：左下角「微软正版登录」→ 浏览器里输入界面显示的代码

配置文件 `config.ini` 与游戏目录同级（exe 目录），可直接编辑。

## 目录结构

```
src/
  ui.h/.cpp        Direct2D 渲染器与控件（玻璃卡片、按钮、输入框、滚动、进度条）
  app.cpp          窗口、页面、任务调度、配置
  mc.h/.cpp        版本清单、安装（libraries/assets/natives）、启动参数、Java 探测
  auth.h/.cpp      微软设备码登录、Xbox/XSTS/Minecraft 认证链
  modrinth.h/.cpp  Modrinth 搜索与下载
  net.h/.cpp       WinHTTP 封装（GET/POST/下载/重定向/解压传输）
  zip.h/.cpp       自研 DEFLATE（inflate）与 ZIP 读取，用于解压 natives
  json.h/.cpp      极简 JSON 解析器
  util.h/.cpp      字符串/路径/文件/配置/日志/任务进度/MD5（离线 UUID，Zelle 实现）
tools/             开发期自测程序（截图、认证、ZIP、安装、启动参数打印）
```

## 关于微软登录

- 默认客户端 ID 为 `6d4cb8ab-d702-46bb-afda-a5aa1dc62817`，可在 `src/auth.cpp` 的 `kDefaultClientId` 修改
- 使用的是**公共客户端 + 设备码流程**，**不需要客户端密码（client secret）**
- Azure 应用注册需满足：支持个人 Microsoft 账户、已开启「允许公共客户端流」
- 登录失败时界面右下角浮层会显示具体阶段与 HTTP 状态；日志页可看到 `Xbox Live / XSTS / Minecraft 登录 / 档案` 每一步的返回码

> ⚠️ 如果你在别处公开过该应用的客户端密码，请到 Azure 门户「证书和密码」中删除并重新生成——公共客户端流程并不需要它。

## 已知边界

- 只支持 Windows 10/11 x64
- 仅支持 1.7 及以上版本的启动参数规则（`arguments.game/jvm`）；更老的版本可下载但启动参数可能不完整
- 不安装 Forge/Fabric 加载器本体（MOD 页只负责往 `mods/` 放文件）
- 正版登录后令牌保存在本地 `config.ini`，启动前会自动用 refresh token 续期
