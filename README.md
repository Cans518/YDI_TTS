<div align="center">
  <img src="assets/icons/cn.ydich.tts.png" width="112" alt="长风 TTS">
  <h1>长风 TTS</h1>
  <p><strong>跨平台串口语音合成调试工具 · 输入文字，调好声音，一键播报</strong></p>
  <p>
    <a href="https://github.com/Cans518/YDI_TTS/releases/latest"><img src="https://img.shields.io/github/v/release/Cans518/YDI_TTS?label=%E6%9C%80%E6%96%B0%E7%89%88%E6%9C%AC&color=0ea5e9" alt="最新版本"></a>
    <img src="https://img.shields.io/badge/Platform-Windows%20%7C%20macOS%20%7C%20Linux-6366f1" alt="支持平台">
    <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPL--3.0--only-2563eb" alt="GPL-3.0-only"></a>
  </p>
  <p>
    <a href="#下载与安装">下载与安装</a> ·
    <a href="#界面预览">界面预览</a> ·
    <a href="#快速上手">快速上手</a> ·
    <a href="#驱动集成">驱动集成</a> ·
    <a href="#相关链接">相关链接</a> ·
    <a href="https://github.com/Cans518/YDI_TTS/issues">问题反馈</a>
  </p>
</div>

---

**长风 TTS** 是为 [一点创绘](https://ydich.cn/) 串口语音模块打造的轻量桌面调试工具，支持 Windows、macOS 与 Linux，开箱即用，助你轻松完成文字播报、声音调校与日常串口联调。

<p align="center">
  <a href="docs/images/connected.png">
    <img src="docs/images/connected.png" width="760" alt="长风 TTS 主窗口：串口已连接，音量设为第 4 档">
  </a>
</p>

## 核心特性

- **流畅中文播报** · 实时显示剩余字数容量（最多 500 字节），支持默认试音短语、个人收藏、播报历史与回车快捷发送；等待模块播报期间可提前编辑下一段文字。
- **精细声音调校** · 提供 5 档音量、语速与音调调节以及 8 种内置音色，支持一键回读模块当前设置并同步显示。
- **便捷串口联调** · 自动感应设备插拔，支持连接测试、蓝牙串口过滤，以及带时间戳的收发记录预览与一键复制。
- **精致双主题界面** · 紧凑清新的固定窗口，支持「浅色（原版）」「暗夜松林」与「跟随系统」外观，支持窗口置顶并记住上次使用的串口。

## 界面预览

> [!NOTE]
> 点击任意预览图可查看原图。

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
    <td><a href="docs/images/frame-drawer.png"><img src="docs/images/frame-drawer.png" alt="查看带时间戳的收发记录并一键复制"></a></td>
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

前往 [**GitHub Releases（最新正式版）**](https://github.com/Cans518/YDI_TTS/releases/latest) 下载对应系统的安装包，可使用同页提供的 `SHA256SUMS` 核对文件完整性。

| 系统 | 下载文件 | 使用方式 |
| --- | --- | --- |
| **Windows x64** | `YDI_TTS-Windows-x64.zip` | 解压到新目录后双击运行 `YDI_TTS.exe` |
| **Ubuntu 24.04 x86_64** | `YDI_TTS-Linux-x86_64.tar.gz` | 完整解压后运行 `./YDI_TTS`（需系统具备中文字体及串口读写权限） |
| **macOS 14+（Apple 芯片）** | `YDI_TTS-macOS-arm64.zip` | 解压后打开 `YDI_TTS.app` |
| **macOS 14+（Intel）** | `YDI_TTS-macOS-x86_64.zip` | 解压后打开 `YDI_TTS.app` |
| **驱动与示例（C / C++ / Python）** | `YDI_TTS-Examples.zip` | 解压后按 `example/README.md` 引入驱动或运行示例 |

> [!TIP]
> - 建议解压至**全新目录**，避免与旧版文件混放。
> - **macOS 首次启动**：如系统提示无法验证开发者，请在「系统设置 → 隐私与安全性」中点击「仍要打开」。
> - **Linux 串口权限**：请确保当前用户对目标串口具备读写权限（Ubuntu 通常将用户加入 `dialout` 组后重新登录即可）。

## 快速上手

1. **连接设备**：将语音模块接入电脑，在下拉框中选择对应串口并点击「打开串口」。
2. **输入播报**：在输入框中输入文字，按 `Enter` 或点击「发送」即可播报；等待模块确认时仍可继续编辑下一段文本。
3. **调节声音**：拖动音量、语速滑块选档后点击对应「设置」立即生效；点击当前音色或「音色音调」可切换音色并微调音调，点击「读取配置」可同步模块当前参数。
4. **更多功能**：右键标题栏或窗口留白可切换主题、置顶窗口、记住上次串口、显示蓝牙串口或打开「硬件联调帧预览」；点击输入框右侧短语图标（或右键输入框）可快速选用试音短语、收藏文本与播报历史。

主题偏好、常用串口、收藏短语与播报历史会自动保存在本地；音量、语速、音调与音色每次打开软件均恢复为默认参数。

### 快捷键

| 快捷键 | 功能 |
| --- | --- |
| `Enter` | 在输入框中快捷发送播报（输入法组字期间交由输入法处理） |
| `Ctrl + Enter` | 全局发送播报 |
| `Ctrl + L` | 聚焦并全选播报文本 |
| `F5` | 刷新串口列表 |
| `Esc` | 关闭当前菜单、短语浮层或抽屉 |
| `方向键` / `Home` / `End` | 调整已聚焦的滑块档位 |
| `←` / `→` / `Space` | 翻阅底栏多页提示 |
| `Alt + F4` | 关闭窗口 |

## 驱动集成

- **C / 单片机**　把 `ydi_tts_protocol.h` 复制到 C99 工程，包含头文件后用自己的 UART 收发组帧数据并解析响应。见 [协议头文件](example/c/ydi_tts_protocol.h)、[Windows 示例](example/c/demo_windows.c) 和 [Linux 示例](example/c/demo_linux.c)。
- **C++**　把 `ydi_tts_protocol.hpp` 复制到 C++17 工程，包含头文件后调用组帧函数和响应解析器。见 [协议头文件](example/cpp/ydi_tts_protocol.hpp)、[Windows 示例](example/cpp/demo_windows.cpp) 和 [Linux 示例](example/cpp/demo_linux.cpp)。
- **Python（pyserial）**　复制 `ydi_tts.py`，安装 pyserial 后导入 `YdiTtsClient`。见 [驱动](example/python/ydi_tts.py) 和 [Python 串口示例](example/python/demo.py)。

也可直接从 [GitHub Releases](https://github.com/Cans518/YDI_TTS/releases/latest) 下载 `YDI_TTS-Examples.zip` 获取完整驱动与示例，编译、运行和移植步骤见 [example/README.md](example/README.md)。

## 问题反馈

使用中遇到任何问题或有功能建议，欢迎前往 [GitHub Issues](https://github.com/Cans518/YDI_TTS/issues) 反馈，反馈时请尽量附上系统版本、软件版本及操作步骤。

## 相关链接

- [多语言协议与串口示例（C / C++ / Python）](example/README.md)
- [B 站视频介绍](https://b23.tv/CDQRwvy)
- [YDI-D42 语音播报器（淘宝）](https://e.tb.cn/h.jRnbds15GKTB5Bl?tk=wADl61XJYpV)
- [一点创绘官网](https://ydich.cn/)

## 开源许可

本项目采用 [GPL-3.0-only](LICENSE) 许可协议，第三方素材与依赖归属详见 [第三方资源与依赖声明](resources/licenses/THIRD_PARTY.md)。
