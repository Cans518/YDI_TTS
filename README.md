<div align="center">
  <img src="assets/icons/cn.ydich.tts.png" width="112" alt="长风 TTS">
  <h1>长风 TTS</h1>
  <p>串口语音合成调试工具 · 输入文字，调好声音，一键播报</p>
  <a href="https://github.com/Cans518/YDI_TTS/actions/workflows/build.yml?query=branch%3Amain"><img src="https://github.com/Cans518/YDI_TTS/actions/workflows/build.yml/badge.svg?branch=main" alt="三端构建"></a>
  <img src="https://img.shields.io/badge/C%2B%2B-23-00599C" alt="C++23">
  <img src="https://img.shields.io/badge/Vue-3-42b883" alt="Vue 3">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPL--3.0--only-blue" alt="GPL-3.0-only"></a>
  <p><a href="#下载">下载应用</a> · <a href="#界面预览">界面预览</a> · <a href="#快速上手">快速上手</a> · <a href="#开发与构建">开发与构建</a> · <a href="https://github.com/Cans518/YDI_TTS/issues">反馈问题</a></p>
</div>

长风 TTS 用于调试一点创绘的串口语音模块。三端共用 C++23 协议与状态管理代码和 Vue 3 界面。

<p align="center">
  <a href="docs/images/connected.png"><img src="docs/images/connected.png" width="760" alt="长风 TTS 主窗口，串口已连接，音量已设为第 4 档"></a>
</p>

## 功能亮点

- **中文播报** · 实时统计 GBK 字节数，支持收藏短语、最近记录和快捷发送。
- **声音调节** · 五档音量、语速和音调，八种内置音色，可回读模块配置。
- **串口联调** · 检测设备插拔、测试连接、查看和复制收发帧。
- **无硬件体验** · 模拟正常应答、命令拒绝和超时，支持浅色与暗色主题。

## 界面预览

以下截图和页首主窗口均由 [Windows 版 v2.0.0-saucer.2](https://github.com/Cans518/YDI_TTS/releases/tag/v2.0.0-saucer.2) 运行时截取，串口数据来自模拟设备。点击图片可查看原图。

<table>
  <tr><th width="50%">暗夜松林主题</th><th width="50%">音色与音调</th></tr>
  <tr>
    <td><a href="docs/images/dark-connected.png"><img src="docs/images/dark-connected.png" alt="暗色主题下的主窗口"></a></td>
    <td><a href="docs/images/dark-sound-drawer.png"><img src="docs/images/dark-sound-drawer.png" alt="选择男声并调整音调"></a></td>
  </tr>
  <tr><th>读取模块配置</th><th>硬件联调帧预览</th></tr>
  <tr>
    <td><a href="docs/images/read-config.png"><img src="docs/images/read-config.png" alt="回读音量、语速、音调和音色"></a></td>
    <td><a href="docs/images/frame-drawer.png"><img src="docs/images/frame-drawer.png" alt="查看带时间戳的发送帧和接收帧"></a></td>
  </tr>
  <tr><th>试音短语与历史记录</th><th>右键菜单与串口偏好</th></tr>
  <tr>
    <td><a href="docs/images/phrases-popover.png"><img src="docs/images/phrases-popover.png" alt="选用试音短语、收藏文本或最近记录"></a></td>
    <td><a href="docs/images/context-menu.png"><img src="docs/images/context-menu.png" alt="切换主题、记住串口、置顶窗口或显示蓝牙串口"></a></td>
  </tr>
</table>

## 下载

从 [main 三端预览版](https://github.com/Cans518/YDI_TTS/releases/tag/v2.0.0-saucer.2) 下载对应压缩包，用同页的 `SHA256SUMS` 核对文件。另有 [master 稳定版](https://github.com/Cans518/YDI_TTS/releases/latest)。

| 平台 | 文件 | 运行方式 |
| --- | --- | --- |
| Windows x64 | `YDI_TTS-Windows-x64.zip` | 解压运行 `YDI_TTS.exe`，需要 WebView2 Runtime |
| Ubuntu 24.04 x86_64 | `YDI_TTS-Linux-x86_64.tar.gz` | 安装 `libwebkit2gtk-4.1-0` 和中文字体，完整解压后运行 `./YDI_TTS`，保留同目录的 `ui/` |
| macOS 14+ Apple 芯片 | `YDI_TTS-macOS-arm64.zip` | 解压后打开 `YDI_TTS.app` |
| macOS 14+ Intel | `YDI_TTS-macOS-x86_64.zip` | 同上 |

macOS 包仅作本地签名，未经 Apple 公证，系统可能阻止首次启动。Linux 用户需具备相应串口设备的读写权限，Ubuntu 上通常由 `dialout` 组管理。

## 快速上手

1. 连接模块，选择对应串口并点击「打开串口」。串口采用 115200 / 8N1。
2. 在单行文本框中输入最多 500 GBK 字节，按回车或点击「发送」。等待模块确认时仍可编辑下一段文本。
3. 音量和语速各有五档，选档后点击对应的「设置」生效。点击当前音色或「音色音调」可打开音色抽屉，右键菜单可打开「硬件联调帧预览」。按 Esc 或点击遮罩可收起抽屉。
4. 右键标题栏或窗口留白可切换「浅色（原版）」「暗夜松林」「跟随系统」，并调整置顶、记住上次串口和显示蓝牙串口等选项。点击输入框内的短语图标或右键输入框，可选用默认试音短语、收藏文本或回填最近播报记录。

窗口固定为 560 × 274 逻辑像素。界面优先使用微软雅黑 UI，帧日志优先使用 Cascadia Mono，均采用 Windows 系统字体。偏好、常用短语和历史保存在本地。音量、语速、音调和音色每次启动都恢复默认参数。

| 快捷键 | 操作 |
| --- | --- |
| Enter | 在单行文本框中发送 |
| Ctrl+Enter | 发送播报 |
| Ctrl+L | 聚焦并全选文本 |
| F5 | 刷新串口 |
| Esc | 关闭当前菜单、短语浮层或抽屉 |
| 方向键、Home、End | 调整已聚焦滑块 |
| 左右方向键、空格 | 翻阅底栏提示 |
| Alt+F4 | 关闭窗口 |

输入法组字期间，回车交由输入法处理。

## 开发与构建

### Linux 和 macOS

串口层直接使用 POSIX 文件描述符、`termios` 和 `poll`。Linux 窗口使用 GTK 3 和 WebKitGTK 4.1，macOS 使用 AppKit 和 WKWebView。两端都用系统 iconv 转换 GBK。

准备 Node.js 24、CMake 3.28+、Ninja、已引导的 vcpkg 和支持 C++23 的编译器。macOS 需安装 Xcode。Ubuntu 24.04 的打包脚本通过 apt 安装构建和虚拟显示依赖。

```bash
export VCPKG_INSTALLATION_ROOT=/path/to/vcpkg
npm --prefix frontend ci
npm --prefix frontend run build
bash scripts/package-unix.sh
```

脚本执行 CTest 和模拟播报启动检查，产物位于 `packages/`。使用 `./YDI_TTS --mock` 或 `YDI_TTS.app/Contents/MacOS/YDI_TTS --mock` 进入模拟模式。

### Windows


应用采用 C++23 和 Saucer v8.0.5。核心库负责协议、事务与状态，Win32 层负责串口和窗口，Saucer 将宿主 RPC 接到 WebView2 中的 Vue 3 界面。前端用 Vite 构建，使用 Reka UI、Tailwind CSS v4 和 Lucide 图标。Vite 将品牌资源从 `assets/` 原样拷贝到 `frontend/dist/`，再由 `saucer_embed` 编译进 EXE。运行时只需 Microsoft Edge WebView2 Runtime，网页资源全部从内嵌同源地址加载。 [WebView2 运行环境](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution)

在 Visual Studio 2022 x64 Developer PowerShell 中使用 MSVC 19.44 或更新版本、CMake 3.28.1 和 Ninja 1.11.1。初始化编译环境后，将 `VCPKG_ROOT` 指向已引导的 vcpkg 根目录。应用预设读取仓库的 manifest 和 overlay ports。`windows-x64-relwithdebinfo` 和 `windows-x64-debug` 使用 `x64-windows-static-md` 静态链接第三方库。

前端构建使用 Node.js 24.13.0 和 npm 11.19.1。应用预设自动复用最新的 `frontend/dist/`，并在产物缺失或输入更新时调用 npm。也可以先手动生成生产包。

```powershell
npm --prefix frontend ci
npm --prefix frontend run build
```

```powershell
$env:VCPKG_ROOT = 'D:\vcpkg'
cmake --preset windows-x64-relwithdebinfo
cmake --build --preset windows-x64-relwithdebinfo
ctest --preset windows-x64-relwithdebinfo
cmake --install build/vcpkg-app --prefix build/vcpkg-dist
(Start-Process -FilePath build/vcpkg-dist/YDI_TTS.exe -WorkingDirectory build/vcpkg-dist -ArgumentList '--smoke-test' -Wait -PassThru).ExitCode
```

首次配置时，vcpkg 在构建目录内下载并安装依赖，也会按端口要求获取其构建工具。Glaze 9.1.0 的端口使用 vcpkg 提供的新版 CMake，应用预设仍可由 CMake 3.28.1 运行。调试构建使用 `windows-x64-debug`。只构建核心和 Win32 层的测试时，依次执行 `cmake --preset core-tests`、`cmake --build --preset core-tests` 和 `ctest --preset core-tests`，无需设置 `VCPKG_ROOT`。

### 单文件绿色版

`windows-x64-portable` 使用 `x64-windows-static` 构建 Release 版，将 VC++ 运行库（`/MT`）、WebView2Loader 和前端资源打包进 EXE。安装后可单独复制 `dist\YDI_TTS.exe` 并双击运行，系统仍需具备 Microsoft Edge WebView2 Runtime。

```powershell
$env:VCPKG_ROOT = 'D:\vcpkg'
cmake --preset windows-x64-portable
cmake --build build/portable
ctest --test-dir build/portable --output-on-failure -V
cmake --install build/portable --prefix dist
```

`dist/` 同时包含发布所需的 `LICENSE` 和 `licenses/`，整个目录由 Git 忽略。

### 无硬件交互测试

双击 `dist\YDI_TTS_Mock.exe` 即可进入无硬件测试模式，也可运行 `dist\YDI_TTS.exe --mock`。窗口启动时选中 COM7，点击「打开串口」即可测试播报、参数设置、配置回读和帧预览。

- COM7 模拟正常模块，保留本次运行中写入的配置，并模拟播报确认等待。
- COM8 模拟模块拒绝命令，COM9 模拟模块超时。两种情况均可体验自动断开。
- 在窗口右键菜单启用「显示蓝牙串口」即可显示虚拟 COM12。

测试模式下的主题、收藏短语等偏好仅在本次运行中生效。

## Windows 演示与 PNG 截图

演示态使用软件串口代替实体模块，适合检查布局、主题和操作状态。支持 `ready`、`connected`、`read-config`、`speech-wait`、`sound-drawer`、`frame-drawer`、`phrases-popover`、`dark-connected`、`dark-sound-drawer` 和 `context-menu`。

```powershell
(Start-Process -FilePath build/vcpkg-app/src/YDI_TTS.exe -ArgumentList '--demo-state=dark-sound-drawer','--screenshot=build/dark-sound-drawer.png' -Wait -PassThru).ExitCode
```

`--screenshot` 等界面和图片资源就绪后调用 WebView2 的 `CapturePreview` 导出 PNG。输出目录须已存在，成功后退出码为 0。图像像素数随 Windows 显示缩放变化。 [WebView2 CapturePreview](https://learn.microsoft.com/microsoft-edge/webview2/reference/win32/icorewebview2#capturepreview)

## 项目结构

| 路径 | 内容 |
| --- | --- |
| [src/core](src/core) | 模块协议、串口事务、偏好与控制器 |
| [src/app](src/app) | 状态序列化、模拟设备和 Windows 宿主 |
| [src/platform](src/platform) · [src/unix](src/unix) | Windows 和 POSIX 平台实现 |
| [frontend](frontend) · [assets](assets) | Vue 界面和品牌资源 |
| [tests](tests) · [GitHub Actions](.github/workflows/build.yml) | 自动测试与三端打包 |

## 参与贡献

提交 [Issue](https://github.com/Cans518/YDI_TTS/issues) 时请提供系统版本、应用版本、模块和 USB 串口型号及复现步骤。向 main 提交改动前请运行对应平台测试。

## 文档与相关链接

[模块协议实现](src/core/tts_protocol.cpp) · [B 站视频介绍](https://b23.tv/CDQRwvy) · [YDI-D42 语音播报器](https://e.tb.cn/h.jRnbds15GKTB5Bl?tk=wADl61XJYpV) · [一点创绘官网](https://ydich.cn/)

## 许可证

项目采用 GPL-3.0-only。品牌图标与依赖的许可归属见 [第三方声明](resources/licenses/THIRD_PARTY.md)。

发布时使用完整的安装目录（绿色版为 `dist/`），并按 GPLv3 提供与该二进制对应的源码及构建脚本。安装目录包含程序、GPLv3 全文及 `licenses/` 中收集的前后端第三方许可和声明。
