<div align="center">
  <img src="assets/icons/cn.ydich.tts.png" width="112" alt="长风 TTS">
  <h1>长风 TTS</h1>
  <p><strong>轻量跨平台串口语音合成调试工具 · 输入文字，调好声音，一键播报</strong></p>
  <p>
    <a href="https://github.com/Cans518/YDI_TTS/releases/latest"><img src="https://img.shields.io/github/v/release/Cans518/YDI_TTS?label=%E6%9C%80%E6%96%B0%E7%89%88%E6%9C%AC&color=0ea5e9" alt="最新版本"></a>
    <a href="https://github.com/Cans518/YDI_TTS/actions/workflows/build.yml?query=branch%3Amain"><img src="https://github.com/Cans518/YDI_TTS/actions/workflows/build.yml/badge.svg?branch=main" alt="三端构建"></a>
    <img src="https://img.shields.io/badge/Platform-Windows%20%7C%20macOS%20%7C%20Linux-6366f1" alt="支持平台">
    <img src="https://img.shields.io/badge/C%2B%2B-23-00599C" alt="C++23">
    <img src="https://img.shields.io/badge/Vue-3-42b883" alt="Vue 3">
    <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPL--3.0--only-2563eb" alt="GPL-3.0-only"></a>
  </p>
  <p>
    <a href="#下载与安装">下载与安装</a> ·
    <a href="#界面预览">界面预览</a> ·
    <a href="#快速上手">快速上手</a> ·
    <a href="#开发与构建">开发与构建</a> ·
    <a href="https://github.com/Cans518/YDI_TTS/issues">问题反馈</a>
  </p>
</div>

---

**长风 TTS** 是为 [一点创绘](https://ydich.cn/) 串口语音合成模块打造的桌面调试工具。全新 **v2.0.0** 采用 **C++23 核心协议层 + 原生系统 WebView + Vue 3 界面** 架构，Windows、macOS 与 Linux 三端共享同一套串口协议与状态机逻辑，体积轻盈、开箱即用，专注提供顺手、稳定的硬件联调与中文播报体验。

<p align="center">
  <a href="docs/images/connected.png">
    <img src="docs/images/connected.png" width="760" alt="长风 TTS 主窗口：串口已连接，音量设为第 4 档">
  </a>
</p>

## 核心特性

- **流畅中文播报** · 实时校验并统计 GBK 字节数（上限 500 字节），支持内置试音短语、收藏夹、最近播报历史与回车快捷发送；等待模块确认期间即可提前编辑下一段内容。
- **精细声音调校** · 提供 5 档音量、语速与音调调节及 8 种内置音色，支持一键回读模块当前配置并自动同步界面状态。
- **可靠串口联调** · 自动监测串口设备热插拔，支持连接握手测试、蓝牙串口过滤，以及带毫秒时间戳的收发帧实时预览与一键复制十六进制报文。
- **精致桌面体验** · 560 × 274 紧凑固定窗口，支持「浅色（原版）」「暗夜松林」与「跟随系统」三种外观，支持窗口置顶与上次串口记忆。

## 界面预览

> [!NOTE]
> 以下预览图展示 v2.0 系列的浅色与暗夜松林双主题、音色调校、配置回读及硬件联调抽屉效果，点击任意图片可查看原图。

<table>
  <tr>
    <th width="50%">暗夜松林主题</th>
    <th width="50%">音色与音调抽屉</th>
  </tr>
  <tr>
    <td><a href="docs/images/dark-connected.png"><img src="docs/images/dark-connected.png" alt="暗夜松林主题主窗口"></a></td>
    <td><a href="docs/images/dark-sound-drawer.png"><img src="docs/images/dark-sound-drawer.png" alt="选择内置音色并微调音调"></a></td>
  </tr>
  <tr>
    <th>模块配置回读</th>
    <th>硬件联调帧预览</th>
  </tr>
  <tr>
    <td><a href="docs/images/read-config.png"><img src="docs/images/read-config.png" alt="回读模块音量、语速、音调与音色"></a></td>
    <td><a href="docs/images/frame-drawer.png"><img src="docs/images/frame-drawer.png" alt="带毫秒时间戳的 TX/RX 十六进制帧预览"></a></td>
  </tr>
  <tr>
    <th>试音短语与播报历史</th>
    <th>右键菜单与串口偏好</th>
  </tr>
  <tr>
    <td><a href="docs/images/phrases-popover.png"><img src="docs/images/phrases-popover.png" alt="选用默认试音、我的收藏或最近历史"></a></td>
    <td><a href="docs/images/context-menu.png"><img src="docs/images/context-menu.png" alt="切换主题、记住串口、窗口置顶或显示蓝牙串口"></a></td>
  </tr>
</table>

## 下载与安装

前往 [**GitHub Releases（最新正式版 v2.0.0）**](https://github.com/Cans518/YDI_TTS/releases/latest) 获取对应平台的发行压缩包，并使用同页附带的 `SHA256SUMS` 校验文件完整性。若需历史 Qt 6 旧版，可查阅 [`oler-qt6`](https://github.com/Cans518/YDI_TTS/tree/oler-qt6) 分支与 [`v1.2.1`](https://github.com/Cans518/YDI_TTS/releases/tag/v1.2.1)。

| 平台 | 发行包 | 运行环境与启动方式 |
| --- | --- | --- |
| **Windows x64** | `YDI_TTS-Windows-x64.zip` | 解压至独立目录后双击 `YDI_TTS.exe`；需系统已安装 [Microsoft Edge WebView2 Runtime](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution)（Win11 默认内置） |
| **Ubuntu 24.04 x86_64** | `YDI_TTS-Linux-x86_64.tar.gz` | 安装 `libwebkit2gtk-4.1-0` 及中文字体；完整解压并保留同级 `ui/` 目录后运行 `./YDI_TTS` |
| **macOS 14+（Apple 芯片）** | `YDI_TTS-macOS-arm64.zip` | 解压后运行 `YDI_TTS.app` |
| **macOS 14+（Intel）** | `YDI_TTS-macOS-x86_64.zip` | 解压后运行 `YDI_TTS.app` |

> [!TIP]
> - **全新目录解压**：v2.0.0 仅分发纯净的真实串口程序，建议解压至新目录，避免与早期预览版测试文件混放。
> - **macOS 首次启动提示**：安装包当前采用本地自签名（未经 Apple 公证），首次打开如遇系统拦截，请在「系统设置 → 隐私与安全性」中点击「仍要打开」。
> - **Linux 串口权限**：请确保当前用户具备目标串口设备的读写权限（Ubuntu 下通常将用户加入 `dialout` 组：`sudo usermod -aG dialout $USER` 后重新登录）。

## 快速上手

1. **连接串口**：将语音模块接入电脑，在下拉框中选择对应串口并点击「打开串口」（固定通信参数为 `115200 / 8N1`）。
2. **输入与播报**：在输入框中键入不超过 500 GBK 字节的文本，按 `Enter` 或点击「发送」即可播报；等待模块确认期间仍可继续输入下一段文本。
3. **声音调校与联调**：拖动音量、语速滑块选档后点击对应「设置」立即写入模块；点击音色徽章或「音色音调」可打开调音抽屉，点击「读取配置」可回读模块当前参数。
4. **帧预览与偏好设置**：在标题栏或界面留白处右键，可切换主题外观、开关窗口置顶 / 记住上次串口 / 显示蓝牙串口，或打开「硬件联调帧预览」；点击输入框内短语图标（或右键输入框）可快速选用试音短语、收藏文本与播报历史。

窗口固定为 **560 × 274** 逻辑像素。主题、串口记忆、收藏短语与播报历史均保存在本地配置文件中；音量、语速、音调与音色每次启动都会恢复至模块默认基准，方便按需读取或下发。

### 快捷键一览

| 快捷键 | 功能说明 |
| --- | --- |
| `Enter` | 在文本输入框内快速发送播报（输入法组字期间交由输入法处理） |
| `Ctrl + Enter` | 全局发送当前播报文本 |
| `Ctrl + L` | 聚焦播报输入框并全选文本 |
| `F5` | 立即刷新可用串口列表 |
| `Esc` | 关闭当前展开的右键菜单、短语浮层或抽屉面板 |
| `方向键` / `Home` / `End` | 精确调整已聚焦的音量、语速或音调滑块 |
| `←` / `→` / `Space` | 翻阅底部提示栏中的分页消息 |
| `Alt + F4` | 关闭窗口 |

## 开发与构建

### 技术架构

- **核心协议层（`src/core`）**：C++23 编写，三端共用，负责 GBK 编码校验、帧封装/解析、串口事务状态机、帧日志与本地偏好持久化。
- **平台与宿主层（`src/platform` · `src/app` · `src/unix`）**：
  - **Windows**：Win32 串口与窗口适配 + [Saucer](https://github.com/saucer/saucer) v8.0.5 + WebView2，前端资源由 `saucer_embed` 直接编译进可执行文件。
  - **Linux**：POSIX `termios` / `poll` 串口 + GTK 3 + WebKitGTK 4.1 + 系统 `iconv`。
  - **macOS**：POSIX `termios` / `poll` 串口 + AppKit + WKWebView + 系统 `iconv`。
- **前端界面（`frontend`）**：Vue 3 + Reka UI + Tailwind CSS v4 + Lucide 图标，使用 Vite 打包，所有资源均本地加载，零外网依赖。

### Linux 与 macOS 构建

准备 **Node.js 24+**、**CMake 3.28+**、**Ninja**、已引导的 **vcpkg** 以及支持 C++23 的编译器（macOS 需安装 Xcode；Ubuntu 24.04 构建脚本会自动通过 `apt` 安装所需开发包与 `xvfb`）：

```bash
export VCPKG_INSTALLATION_ROOT=/path/to/vcpkg
npm --prefix frontend ci
npm --prefix frontend run build
bash scripts/package-unix.sh
```

构建脚本将自动运行 `ctest` 与无头启动自检，打包结果输出至 `packages/`。

### Windows 构建

在 **Visual Studio 2022 x64 Developer PowerShell** 中，准备 **MSVC 19.44+**、**CMake 3.28.1+**、**Ninja 1.11.1+**、**Node.js 24+** 以及已引导的 **vcpkg**。

1. **构建前端资源**（CMake 预设也会在产物缺失或源码更新时自动触发 `npm`）：

```powershell
npm --prefix frontend ci
npm --prefix frontend run build
```

2. **标准开发构建与自检**（`windows-x64-relwithdebinfo` 使用 `x64-windows-static-md` 静态链接第三方依赖；调试版可用 `windows-x64-debug`）：

```powershell
$env:VCPKG_ROOT = 'D:\vcpkg'
cmake --preset windows-x64-relwithdebinfo
cmake --build --preset windows-x64-relwithdebinfo
ctest --preset windows-x64-relwithdebinfo
cmake --install build/vcpkg-app --prefix build/vcpkg-dist
(Start-Process -FilePath build/vcpkg-dist/YDI_TTS.exe -WorkingDirectory build/vcpkg-dist -ArgumentList '--smoke-test' -Wait -PassThru).ExitCode
```

> [!NOTE]
> 如仅需编译并验证核心协议与 Win32 单元测试，可直接运行 `cmake --preset core-tests`、`cmake --build --preset core-tests` 与 `ctest --preset core-tests`，无需配置 `VCPKG_ROOT`。

3. **单文件绿色版构建**（`windows-x64-portable` 使用 `x64-windows-static` 与 `/MT` 将运行库、WebView2Loader 及前端资源全部内嵌进单个 EXE）：

```powershell
$env:VCPKG_ROOT = 'D:\vcpkg'
cmake --preset windows-x64-portable
cmake --build build/portable
ctest --test-dir build/portable --output-on-failure -V
cmake --install build/portable --prefix dist
```

安装完成后，`dist/` 包含独立可运行的 `YDI_TTS.exe` 以及分发所需的 `LICENSE` 与 `licenses/` 目录（已由 `.gitignore` 忽略）。

### 自动化测试与发布门禁

- 模拟串口仅链接至单元测试目标，不会编入任何平台的正式发行程序。
- Linux 与 macOS 集成基于系统伪终端（PTY）的收发、串口独占与重连测试。
- 三端发行包在 CI 中均执行 `--smoke-test`（验证窗口初始化与 560 × 274 精确布局，不触碰真实串口）、旧参数拒绝检查及 `scripts/check-package.py` 二进制纯净度审计；四端构建全部通过后统一生成 `SHA256SUMS` 并发布。

## 项目结构

| 目录 / 文件 | 说明 |
| --- | --- |
| [`src/core`](src/core) | 语音模块协议编解码、串口事务状态机、帧日志与偏好管理 |
| [`src/app`](src/app) | 前后端状态序列化、测试用模拟串口与 Windows Saucer 宿主 |
| [`src/platform`](src/platform) · [`src/unix`](src/unix) | Windows Win32 与 Linux / macOS 原生平台实现 |
| [`frontend`](frontend) · [`assets`](assets) | Vue 3 桌面界面源码与品牌图标资源 |
| [`tests`](tests) · [`.github/workflows/build.yml`](.github/workflows/build.yml) | C++ 单元/集成测试与三端自动化构建发布流水线 |

## 参与贡献

欢迎通过 [GitHub Issues](https://github.com/Cans518/YDI_TTS/issues) 提交问题反馈或改进建议！提交 Bug 时建议附上操作系统版本、应用版本、语音模块与 USB 转串口芯片型号及复现步骤。向 `main` 提交 Pull Request 前请确保对应平台的单元测试与自检全部通过。

## 相关链接

- [模块通信协议实现 (`tts_protocol.cpp`)](src/core/tts_protocol.cpp)
- [B 站视频介绍](https://b23.tv/CDQRwvy)
- [YDI-D42 语音播报器（淘宝）](https://e.tb.cn/h.jRnbds15GKTB5Bl?tk=wADl61XJYpV)
- [一点创绘官网](https://ydich.cn/)

## 开源许可

本项目依据 [GPL-3.0-only](LICENSE) 协议开源。品牌素材与前后端第三方依赖的完整归属及许可说明请参阅 [第三方资源与依赖声明](resources/licenses/THIRD_PARTY.md)。

二次分发二进制包时，请保留完整安装目录中的 `LICENSE` 与 `licenses/` 文件夹，并遵循 GPLv3 要求提供对应版本的源码与构建脚本。
