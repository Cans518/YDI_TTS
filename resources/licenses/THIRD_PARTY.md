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

## 编入程序的依赖

- Saucer v8.0.5 提供原生窗口和 WebView2 宿主。此项目在构建时修补环境和控制器创建失败的处理。 [Saucer 许可](https://github.com/saucer/saucer/blob/v8.0.5/LICENSE)
- Glaze v7.0.2 用于宿主 RPC 的 JSON 序列化。 [Glaze 许可](https://github.com/stephenberry/glaze/blob/v7.0.2/LICENSE)
- Saucer 的静态库和头文件依赖还包括 coco 4.3.0、lockpp 3.2.0、flagpp 3.1.0、rebind 5.3.1、ereignis 6.3.0、polo 1.0.2 和 saucer-fill 1.3.0。
- saucer/embed v1.1.1 生成编入程序的资源代码。 [embed 许可](https://github.com/saucer/embed/blob/v1.1.1/LICENSE)

上述组件均采用 MIT License。发布包 `licenses/` 中收录构建使用的每个组件的完整版权和许可文本。

## Microsoft Edge WebView2

Saucer 使用 Microsoft.Web.WebView2 SDK 1.0.3650.58，程序静态链接 `WebView2LoaderStatic.lib`。SDK 随附的 `LICENSE.txt` 和 `NOTICE.txt` 收录在发布包的 `licenses/WebView2/`。运行时由 Microsoft 提供并适用其运行时许可。 [SDK NuGet 包与许可证](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.3650.58) · [WebView2 运行时分发](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution)
