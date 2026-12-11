# 资源与依赖说明

项目源码采用根目录 `LICENSE` 中的 GPL-3.0-only。下面列出的资源与依赖按各自许可分发。

## 项目素材

`resources/icons/app.ico`、`assets/icons/cn.ydich.tts.png` 和 `assets/icons/chevron.svg` 由长风 TTS 项目随原 Qt 版提供。`assets/images/background.webp` 是同项目 `resources/images/background.png` 的 WebP 版本。这些项目资源沿用原仓库的 GPL-3.0-only 声明。 [原 Qt 版资源与声明](https://github.com/Cans518/YDI_TTS/tree/3f90091218674a8db2d49a7dae0dffff3a8b95c4/resources)

## 品牌图标

`bilibili.svg` 和 `taobao.svg` 来自 Remix Icon **v4.6.0**（Remix Design），采用 Apache License 2.0。

- Bilibili：[bilibili-fill.svg](https://github.com/Remix-Design/RemixIcon/blob/v4.6.0/icons/Logos/bilibili-fill.svg)
- 淘宝：[taobao-fill.svg](https://github.com/Remix-Design/RemixIcon/blob/v4.6.0/icons/Logos/taobao-fill.svg)
- 原始许可：[License](https://github.com/Remix-Design/RemixIcon/blob/v4.6.0/License)，完整副本见 `remixicon-LICENSE.txt`。

本项目仅修改 SVG 的填充颜色：Bilibili 为 `#df668c`，淘宝为 `#d96a29`；路径和比例保持不变。图标随程序资源打包，显示时无需联网。

## 一点创绘官网图标

`ydich.png` 取自 [一点创绘官网](https://ydich.cn/) 首页声明的 [shortcut icon](https://ydich.cn/wp-content/uploads/2025/01/2025012015415016.png)，用于官网跳转入口。

保持完整图形、原配色和比例，将原图等比缩小并居中放置在 192 × 192 的透明 PNG 画布上。图标随程序资源打包。

原图属于一点创绘。仓库记录了素材来源和加工过程，再分发授权待权利人确认。

## 字体

`LXGWWenKaiMonoGBScreen.ttf` 为 LXGW WenKai Mono GB Screen 1.510，采用 SIL Open Font License 1.1。完整许可及版权信息见 `font-OFL.txt`，来源为 [对应版本](https://github.com/lxgw/LxgwWenKai-Screen/tree/v1.510)。未修改字体文件。

## vcpkg 依赖

内置端口使用 vcpkg 基线 `a883d1219da1209e38c5bec577673ae309788a89`。应用以 `x64-windows-static-md` 为目标，构建工具使用 `x64-windows`。

| 包 | 版本 | 来源 | 用途 |
| --- | --- | --- | --- |
| saucer | 8.0.5 | 仓内 overlay | 原生窗口和 WebView2 宿主，含环境与控制器创建错误处理补丁 |
| glaze | 9.1.0 | 内置 | 偏好文档和 WebView RPC 的 JSON 序列化 |
| coco | 4.3.0 | 仓内 overlay | Saucer 协程工具 |
| curve-ereignis | 6.3.0 | 仓内 overlay | Saucer 事件库 |
| curve-lockpp | 3.2.0 | 内置 | Saucer 互斥锁工具 |
| curve-flagpp | 3.1.0 | 内置 | Saucer 枚举位运算工具 |
| curve-rebind | 5.3.1 | 内置 | Saucer C++ 反射工具 |
| polo | 1.0.2 | 仓内 overlay | Saucer 资源池 |
| saucer-fill | 1.3.0 | 仓内 overlay | Saucer 标准库配置，使用 MSVC 自带的实现 |
| saucer-embed | 1.1.1 | 仓内 overlay | 生成编入程序的资源代码 |
| webview2-sdk | 1.0.4370.26#1 | 仓内 overlay | 基线 SDK 与静态加载器，额外保留 SDK 的再分发声明 |
| asio | 1.38.2 | 内置 | 串口异步 I/O 与单调定时器，Boost Software License 1.0 |
| utfcpp | 5.0.1 | 内置 | 严格校验和转换 UTF，Boost Software License 1.0 |
| cxxopts | 3.3.1#1 | 内置 | 命令行解析，MIT |
| doctest | 2.5.3 | 内置 | 仅测试目标使用，应用 EXE 无此依赖，MIT |
| wil | 1.0.260126.7 | 内置 | Win32 句柄管理及 WebView2 SDK 端口依赖 |
| vcpkg-cmake | 2026-11-09 | 内置 | 端口构建工具 |
| vcpkg-cmake-config | 2026-07-21 | 内置 | 端口打包工具 |

许可另有标注的依照各包原始许可。其余开源包采用 MIT License。`cmake --install` 从 `vcpkg_installed` 收集编入程序的库、Saucer 所用的标准库配置和资源生成脚本的完整版权及许可文本，随发布包交付。启用测试时也收录独立的 doctest 许可文本。

## 前端依赖

| 项目 | 用途 | 许可 |
| --- | --- | --- |
| [Vue 3](https://github.com/vuejs/core/blob/main/LICENSE) | 响应式界面 | MIT |
| [Reka UI](https://github.com/unovue/reka-ui/blob/v2/LICENSE) | 界面交互原语 | MIT |
| [Tailwind CSS v4](https://github.com/tailwindlabs/tailwindcss/blob/main/LICENSE) | CSS 样式 | MIT |
| [Lucide](https://lucide.dev/license) | 界面图标 | ISC，Feather 部分采用 MIT |
| [Vite](https://github.com/vitejs/vite/blob/main/LICENSE.md) | 构建工具 | MIT |

`frontend/package-lock.json` 记录完整的依赖版本。Vite 生成已打包 JavaScript 库的许可汇总，Tailwind CSS 的完整许可一并导出。`cmake --install` 将这两份声明放入发布目录的 `licenses/frontend/`。

## Microsoft Edge WebView2

程序静态链接 Microsoft.Web.WebView2 SDK 1.0.4370.26 的 `WebView2LoaderStatic.lib`。SDK 随附的 `LICENSE.txt` 和 `NOTICE.txt` 收录在发布包的 `licenses/WebView2/`。运行时由 Microsoft 提供并适用其运行时许可。 [SDK 包与许可证](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.4370.26) · [WebView2 运行时分发](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution)
