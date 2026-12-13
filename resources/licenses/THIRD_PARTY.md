# 第三方资源与依赖声明

本项目源代码遵循根目录 [`LICENSE`](../../LICENSE) 中的 **GPL-3.0-only** 开源协议。下列项目素材、品牌图标及前后端第三方依赖均依照各自许可条款使用与分发。

## 项目自有素材

`resources/icons/app.ico`、`assets/icons/cn.ydich.tts.png` 与 `assets/icons/chevron.svg` 沿用自长风 TTS 原 Qt 6 版本；`assets/images/background.webp` 为原 `resources/images/background.png` 的 WebP 转换版本。上述资源均继承原仓库的 **GPL-3.0-only** 声明（参见 [原 Qt 版资源目录](https://github.com/Cans518/YDI_TTS/tree/3f90091218674a8db2d49a7dae0dffff3a8b95c4/resources)）。

## 品牌图标

`assets/icons/bilibili.svg` 与 `assets/icons/taobao.svg` 源自 [Remix Icon](https://github.com/Remix-Design/RemixIcon) **v4.6.0**（Remix Design），采用 **Apache License 2.0**：

- Bilibili：[bilibili-fill.svg](https://github.com/Remix-Design/RemixIcon/blob/v4.6.0/icons/Logos/bilibili-fill.svg)
- 淘宝：[taobao-fill.svg](https://github.com/Remix-Design/RemixIcon/blob/v4.6.0/icons/Logos/taobao-fill.svg)
- 许可证文本：[Remix Icon License](https://github.com/Remix-Design/RemixIcon/blob/v4.6.0/License)（完整副本见同目录 `remixicon-LICENSE.txt`）

本项目仅对 SVG 填充色作了配色调整（Bilibili 设为 `#df668c`，淘宝设为 `#d96a29`），图形路径与比例均保持不变。图标已随前端资源打包，运行时无需联网请求。

## 一点创绘官网图标

`assets/icons/ydich.png` 取自 [一点创绘官网](https://ydich.cn/) 首页声明的 [站点图标](https://ydich.cn/wp-content/uploads/2025/01/2025012015415016.png)，仅用于软件顶栏的官网快捷入口。

在完整保留原图形、配色与宽高比的前提下，原图被等比缩放并居中置入 `192 × 192` 透明 PNG 画布中，随程序本地资源一并打包。原图版权归属一点创绘，仓库如实记录素材来源与处理方式，再分发授权以权利人确认为准。

## C++ 与构建依赖（vcpkg）

内置端口锁定于 vcpkg 基线 `a883d1219da1209e38c5bec577673ae309788a89`。Windows 标准预设采用 `x64-windows-static-md`（绿色版采用 `x64-windows-static`），宿主构建工具使用 `x64-windows`。

| 依赖包 | 版本 | 来源 | 用途与许可说明 |
| --- | --- | --- | --- |
| `saucer` | 8.0.5 | 仓内 overlay | 原生窗口与 WebView2、WebKitGTK 6.0、WKWebView 宿主，包含 WebView2 环境及控制器创建错误处理补丁（MIT） |
| `glaze` | 9.1.0 | vcpkg 内置 | 偏好配置与 WebView RPC 的 JSON 序列化（MIT） |
| `coco` | 4.3.0 | 仓内 overlay | Saucer 协程基础组件（MIT） |
| `curve-ereignis` | 6.3.0 | 仓内 overlay | Saucer 事件分发库（MIT） |
| `curve-lockpp` | 3.2.0 | vcpkg 内置 | Saucer 互斥锁封装（MIT） |
| `curve-flagpp` | 3.1.0 | vcpkg 内置 | Saucer 枚举位运算工具（MIT） |
| `curve-rebind` | 5.3.1 | vcpkg 内置 | Saucer C++ 反射工具（MIT） |
| `polo` | 1.0.2 | 仓内 overlay | Saucer 资源池工具（MIT） |
| `saucer-fill` | 1.3.0 | 仓内 overlay | Saucer 标准库兼容层（MIT） |
| `nontype_functional` | 1.0.2 | 仓内 overlay | macOS 的 `move_only_function` 兼容实现（BSD-2-Clause） |
| `range-v3` | 0.12.0 | vcpkg 内置 | macOS 的 `join_with` 兼容实现（BSL-1.0 AND MIT AND (NCSA OR MIT)） |
| `saucer-embed` | 1.1.1 | 仓内 overlay | 将前端静态产物生成为内嵌 C++ 资源代码（MIT） |
| `webview2-sdk` | 1.0.4370.26#1 | 仓内 overlay | WebView2 SDK 与静态加载器，保留 Microsoft 再分发声明 |
| `asio` | 1.38.2 | vcpkg 内置 | 串口异步 I/O 与单调定时器（Boost Software License 1.0） |
| `utfcpp` | 5.0.1 | vcpkg 内置 | 严格 UTF-8 / UTF-16 校验与编码转换（Boost Software License 1.0） |
| `cxxopts` | 3.3.1#1 | vcpkg 内置 | 命令行参数解析（MIT） |
| `doctest` | 2.5.3 | vcpkg 内置 | 单元测试框架，仅用于测试目标，不编入正式应用（MIT） |
| `wil` | 1.0.260126.7 | vcpkg 内置 | Win32 句柄管理及 WebView2 SDK 端口依赖（MIT） |
| `vcpkg-cmake` | 2026-11-09 | vcpkg 内置 | vcpkg 端口构建辅助脚本（MIT） |
| `vcpkg-cmake-config` | 2026-07-21 | vcpkg 内置 | vcpkg 端口配置辅助脚本（MIT） |

执行 `cmake --install` 时，构建系统会自动从 `vcpkg_installed` 收集编入程序的各依赖库、标准库配置及资源生成工具的完整版权与许可文本，统一收录于发布包的 `licenses/` 目录中。

## 前端依赖

| 项目 | 用途 | 许可证 |
| --- | --- | --- |
| [Vue 3](https://github.com/vuejs/core/blob/main/LICENSE) | 响应式界面框架 | MIT |
| [Reka UI](https://github.com/unovue/reka-ui/blob/v2/LICENSE) | 无障碍交互原语组件 | MIT |
| [Tailwind CSS v4](https://github.com/tailwindlabs/tailwindcss/blob/main/LICENSE) | 原子化样式引擎 | MIT |
| [Lucide](https://lucide.dev/license) | 界面线性图标集 | ISC（Feather 衍生部分为 MIT） |
| [Vite](https://github.com/vitejs/vite/blob/main/LICENSE.md) | 前端构建与打包工具 | MIT |

完整依赖版本锁定于 [`frontend/package-lock.json`](../../frontend/package-lock.json)。构建时 Vite 会自动汇总已打包前端库的许可文本并导出 Tailwind CSS 完整许可，安装阶段统一放入发布目录的 `licenses/frontend/`。

## Microsoft Edge WebView2

Windows 版静态链接 `Microsoft.Web.WebView2` SDK `1.0.4370.26` 提供的 `WebView2LoaderStatic.lib`，其随附的 `LICENSE.txt` 与 `NOTICE.txt` 已收录至发布包的 `licenses/WebView2/` 目录。WebView2 运行时由 Microsoft 分发并适用其官方运行时许可条款：

- [NuGet SDK 包与许可证](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.4370.26)
- [WebView2 运行时分发说明](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution)
