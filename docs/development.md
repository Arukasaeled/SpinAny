# 开发索引

SpinAny 以 C++20 编写。Windows Graphics Capture 提供实时窗口纹理，D3D11 处理变换，DirectComposition 将结果合成到桌面。以下路径均相对仓库根目录。

## 目录

| 路径 | 内容 |
| --- | --- |
| [`src/`](../src/) | 原生代码、着色器与程序图标 |
| [`tests/`](../tests/) | 核心、集成及真实桌面测试 |
| [`tools/`](../tools/) | 构建工具链和图标生成脚本 |
| [`docs/`](./) | 使用手册、开发索引和产品图 |
| [`build.ps1`](../build.ps1) | Windows x64 构建入口 |
| [`config.example.json`](../config.example.json) | 可选配置样例 |

## 源码入口

| 想改的内容 | 入口 |
| --- | --- |
| 全局手势、托盘、停靠和悬停 | [`src/main.cpp`](../src/main.cpp)、[`src/mouse.cpp`](../src/mouse.cpp) |
| 捕获共享、投影窗口生命周期 | [`src/capture.cpp`](../src/capture.cpp)、[`src/surface.cpp`](../src/surface.cpp) |
| 原窗口可见性和异常恢复 | [`src/veil.cpp`](../src/veil.cpp) |
| 渲染、投影命中、应用输入映射 | [`src/render.cpp`](../src/render.cpp)、[`src/plane.h`](../src/plane.h)、[`src/input.h`](../src/input.h) |
| 物理玩法、布局、菜单 | [`src/motion.cpp`](../src/motion.cpp)、[`src/layout.cpp`](../src/layout.cpp)、[`src/menu.cpp`](../src/menu.cpp) |
| 用户配置 | [`src/config.cpp`](../src/config.cpp)、[`config.example.json`](../config.example.json) |

## 本地验证

从根目录运行以下命令。默认使用增量构建，生成文件和依赖缓存放在 `build/`。

```powershell
powershell -File .\build.ps1 -Stage
powershell -File .\tests\config.ps1
powershell -File .\tests\run.ps1
```

`tests/run.ps1` 需要交互式 Windows 桌面及 WebView2 Runtime。WebView2 SDK 只在测试中使用，缺失时从 NuGet 下载到本地。[`tests/desktop/`](../tests/desktop/) 下的真实桌面脚本需要先退出 SpinAny，并使用默认构建生成的根目录 EXE。测试会操作系统鼠标和键盘，请在空闲且未锁定的桌面上运行。

修改停靠行为时，可运行 `tests/desktop/verify-dock.ps1`。重点检查鼠标停在唤出点仍保持展开、切到相邻卡片后正确切换，以及离开后按延时收起。

[使用手册](guide.md)保留了完整操作说明、历史测试和已知限制。
