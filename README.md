<p align="center">
  <img src="docs/images/logo.png" width="112" height="112" alt="SpinAny Logo">
</p>

<h1 align="center">SpinAny</h1>

<p align="center"><strong>让桌面成为你的玩具</strong></p>

<p align="center">在 Windows 上旋转、倾斜和折叠应用窗口，照常点击、滚动和打字。</p>

<p align="center">
  <a href="https://github.com/Arukasaeled/SpinAny/releases/latest"><img src="https://img.shields.io/github/v/release/Arukasaeled/SpinAny" alt="最新版本"></a>
  <a href="#开始使用"><img src="https://img.shields.io/badge/Windows%2011-x64-2563EB" alt="Windows 11 x64"></a>
  <a href="https://github.com/Arukasaeled/SpinAny/stargazers"><img src="https://img.shields.io/github/stars/Arukasaeled/SpinAny" alt="GitHub Stars"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-22863A" alt="MIT 许可证"></a>
</p>

<p align="center">
  <a href="https://github.com/Arukasaeled/SpinAny/releases/latest/download/SpinAny.exe"><strong>下载 Windows x64</strong></a> ·
  <a href="docs/guide.md">使用手册</a> ·
  <a href="docs/development.md">开发索引</a>
</p>

![SpinAny 桌面玩法总览](docs/images/P3.png)

## 开始使用

下载 [`SpinAny.exe`](https://github.com/Arukasaeled/SpinAny/releases/latest/download/SpinAny.exe)，双击运行，无需安装。

在目标窗口上按住 **Ctrl + Alt**，轻点右键打开玩法菜单。按 **Ctrl + Alt + End** 恢复全部窗口并退出。

想临时操作一个原窗，按住 **Ctrl + Alt + 空格**，松开空格后恢复变换。从 [v0.1.1](https://github.com/Arukasaeled/SpinAny/releases/tag/v0.1.1) 起，右击托盘图标选择「暂停手势并显示原窗」可以保留所有窗口的布局，选择「继续手势」即可恢复投影。

查看 [v0.1.1 使用手册](https://github.com/Arukasaeled/SpinAny/blob/v0.1.1/docs/guide.md)了解该版本的操作。开发中的功能记录在[主分支手册](docs/guide.md)。

## 从源码运行

使用 Visual Studio 2022 的 C++ x64 工具和 Windows 11 SDK 10.0.26100 或更新版本。在仓库根目录运行以下命令，生成 `build\SpinAny.exe` 并验证核心逻辑。

```powershell
powershell -File .\build.ps1 -Stage
powershell -File .\tests\run-headless.ps1
```

**切换版本前先从托盘退出旧版。** SpinAny 一次只运行一个实例。如果旧版还在运行，双击新版只会打开旧版指南。需要自定义组合键、滚轮速度或其他设置时，先把[配置样例](config.example.json)另存为 `build\config.json`，选项见[使用手册的配置说明](docs/guide.md#配置)。双击 `build\SpinAny.exe` 启动源码版。

程序从 [`src/app/main.cpp`](src/app/main.cpp) 启动。[`src/`](src/) 按功能组织源码，[`tools/`](tools/) 提供构建工具，[`tests/`](tests/) 按运行环境组织测试，[`docs/`](docs/) 保存手册和展示图。[`.github/workflows/`](.github/workflows/) 运行 Windows 构建与验证，`build/` 保存本地生成文件。各模块入口和 Windows 测试条件见[开发索引](docs/development.md)。

## 玩法展示

![窗口旋转与透视倾斜](docs/images/P1.png)

按住 **Ctrl + Alt**，左键拖动窗口外侧可旋转，右键拖动可倾斜。

![由下至上的手风琴、图钉、布料与切割效果](docs/images/P2.png)

从下往上依次是手风琴折叠、图钉、布料和切割。松开组合键后，可以直接点击变形后的画面。部分应用的输入限制见[使用手册](docs/guide.md#实现与边界)。

## 许可证

SpinAny 软件采用 [MIT 许可证](LICENSE)。展示图中的第三方壁纸和应用内容仍归各自权利人所有。
