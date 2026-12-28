# AuroraMarkdown

[English](README.md) · **简体中文**

一款适用于 macOS 和 Windows 的轻量 Markdown 编辑器。打开文件夹，点击段落就能原地修改，边写边看排版效果。笔记保留在原来的目录里，无需注册账号，断网也能写作、搜索和预览。

[使用指南](docs/guide.zh-CN.md) · [渲染示例](docs/demo.md) · [贡献指南](CONTRIBUTING.md) · [更新记录](CHANGELOG.md) · [MIT 许可证](LICENSE)

**0.1.0 原生版尚未发布。** 编辑器采用共享的 C++17 核心，macOS 界面使用 AppKit，Windows 界面使用 Win32。运行时无需 Qt 或内嵌浏览器。

![AuroraMarkdown 即时渲染界面，左侧是工作区目录，中间是流程图、公式和代码，右侧是文档大纲](shots/native-zh.png)

*截图来自 AuroraMarkdown 0.1.0 macOS 原生版。*

## 写作、校对与阅读

- **即时渲染**　点击段落即可编辑，按 `Esc` 收起当前段落的 Markdown 源码。
- **分栏**　左边编辑源码，右边实时预览。遇到较宽的表格或流程图，可以拖动分隔线调整两边的宽度。
- **阅读**　隐藏格式工具栏，通读整篇文档。

打开[项目进度示例](docs/demo.md)，切换到分栏模式，就能对照查看源码和预览。原生版支持常用 TeX 符号、基础代码高亮，以及简单的 Mermaid 流程图、时序图和饼图。支持的语法范围见[使用指南](docs/guide.zh-CN.md)。

## 管理本地文档

- **整理与查找**　在侧栏拖动文档整理目录，用 `[[笔记名]]` 关联不同文档。通过大纲跳转到某个标题，或在已加载的文档中全文搜索。
- **配色与字体**　从 10 套浅色和 10 套深色配色中各选一套。正文、标题和代码可以分别设置字体，导入的字体仅供应用使用。
- **找回历史版本**　每篇文档最多保留 24 个本地快照。保存时，如果其他程序改过原文件，应用会在覆盖前提醒你。
- **格式转换**　将 Word、Excel 和带文字层的 PDF 转成 Markdown。可以导出 HTML、DOCX 或 EPUB，也可以通过系统打印保存为 PDF。完整格式列表和限制见[使用指南](docs/guide.zh-CN.md)。

## 从源码构建

仓库的 `third_party/` 目录已包含所需的 C 和 C++ 依赖。在项目根目录运行对应平台的命令，脚本会构建应用、运行测试，并将压缩包写入 `dist/native/`。

| 平台 | 构建工具 | 命令 |
| --- | --- | --- |
| macOS | Xcode 命令行工具、CMake 3.21 或更新版本 | `sh tools/macos.sh` |
| Windows | Visual Studio 2022 的 C++ 桌面开发组件、Windows SDK、CMake 3.21 或更新版本、PowerShell | `.\tools\windows.ps1` |

使用临时工作区测试的方法和源码目录说明见[贡献指南](CONTRIBUTING.md)。

## 运行本地构建的应用

原生版和旧版共用本地工作区。如果你正在使用旧版，请先保存文档、导出备份并关闭旧版，再打开原生版。

| 平台 | 压缩包 | 安装方式 |
| --- | --- | --- |
| macOS 14 及以上，支持 Apple Silicon 和 Intel | `AuroraMarkdown-macOS-universal.zip` | 解压后将 `AuroraMarkdown.app` 拖入「应用程序」。 |
| Windows 10 / 11 x64 | `AuroraMarkdown-Windows-x64.zip` | 完整解压后运行 `AuroraMarkdown.exe`。 |

Mac 版采用本地临时签名，尚未通过 Apple 公证。Windows 版尚未签名。原生版已在 Apple Silicon 上实测，Intel Mac 和 Windows 仍待实机验证。

## 开始写作

1. 点击「新建」旁的文件夹图标，选择存放 Markdown 文件的目录。
2. 打开已有文件或新建笔记。按 `⌘S`（Mac）或 `Ctrl+S`（Windows）写入磁盘。首次保存新文档时选择文件位置。
3. 点击顶栏的语言图标，可选择「跟随系统」「简体中文」或「English」。中文系统默认使用简体中文，其他系统默认使用英文。手动选择后，重启应用也会保留设置。

## 许可证

AuroraMarkdown 采用 [MIT 许可证](LICENSE)。随应用打包的第三方依赖使用各自的[许可证](resources/NOTICES.txt)。
