# SpinAny

**让桌面成为你的玩具**

![SpinAny 桌面玩法总览](docs/images/P3.png)

窗口也可以不端端正正。给它转个角度，把一角绕到你面前，再照常点击、滚动和打字。SpinAny 是一个原生 Windows 工具，让你直接摆弄正在使用的应用窗口。

## 先转一转

![窗口旋转与透视倾斜](docs/images/P1.png)

按住 **Ctrl + Alt**，左键拖窗口外侧可以旋转，右键拖动可以倾斜。把窗口拖到桌面边缘还能收成一片百叶窗，悬停就展开。鼠标留在唤出点时，它会等你。

## 再折一折

![由下至上的手风琴、图钉、布料与切割效果](docs/images/P2.png)

如你所见，按从下到上的层级分别是手风琴，图钉，布料与切割。并且全都可原生级操作

## 在 Windows 上试试

在 Windows 11 上安装 Visual Studio 2022 的 C++ x64 构建工具及 Windows 11 SDK 10.0.26100 或更新版本。在仓库根目录构建并启动。

```powershell
powershell -File .\build.ps1
.\SpinAny.exe
```

在目标窗口上按住 **Ctrl + Alt**，轻点右键就能打开玩法菜单。玩够了，按 **Ctrl + Alt + Backspace** 恢复当前窗口，或按 **Ctrl + Alt + End** 恢复全部窗口并退出。

[使用手册](docs/guide.md)涵盖快捷键、配置与兼容边界。遇到输入法或独立弹窗位置偏移时，可以用 **Ctrl + Alt + 空格** 临时回到原窗口。

## 项目地图

| 路径 | 内容 |
| --- | --- |
| [`src/`](src/) | C++、Win32、窗口捕获、GPU 渲染与交互 |
| [`tests/`](tests/) | 核心、集成及真实桌面测试 |
| [`tools/`](tools/) | 构建工具链和图标生成脚本 |
| [`docs/`](docs/) | 手册、开发索引及产品图 |
| [`build.ps1`](build.ps1) | 构建入口，使用 `-Stage` 将程序输出到本地 `build/` |
| [`config.example.json`](config.example.json) | 可选配置样例 |

从[开发索引](docs/development.md)可以找到要改的模块和对应测试。
