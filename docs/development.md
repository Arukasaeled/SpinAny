# 开发索引

SpinAny 以 C++20 编写。Windows Graphics Capture 提供实时窗口纹理，D3D11 处理变换，DirectComposition 将结果合成到桌面。以下路径均相对仓库根目录。

## 目录

| 路径 | 内容 |
| --- | --- |
| [`src/`](../src/) | 原生代码、着色器与程序图标 |
| [`tests/`](../tests/) | PowerShell 测试入口，按运行环境选择下列用例 |
| [`tests/unit/`](../tests/unit/) | 几何、运动、按键和目标选择，可无桌面运行 |
| [`tests/windows/`](../tests/windows/) | 配置、恢复及独立桌面上的指南、控制器和输入测试 |
| [`tests/integration/`](../tests/integration/) | 渲染、捕获、Win32 和 WebView2 样本及延迟测量 |
| [`tests/desktop/`](../tests/desktop/) | 会移动系统指针或发送按键的真实桌面脚本 |
| [`tools/`](../tools/) | 构建工具链和图标生成脚本 |
| [`docs/`](./) | 使用手册、开发索引和产品图 |
| [`build.ps1`](../build.ps1) | Windows x64 构建入口 |
| `build/` | 本地生成目录。暂存版为 `SpinAny.exe`，`obj/` 保存目标文件、着色器头文件和版本资源，`tests/` 保存测试程序，`websdk/` 缓存 WebView2 SDK |
| [`VERSION`](../VERSION) | EXE 的文件版本和产品版本 |
| [`config.example.json`](../config.example.json) | 可选配置样例 |

## 源码入口

| 模块 | 入口 |
| --- | --- |
| [`src/app/`](../src/app/) | [主控制器](../src/app/main.cpp)、[配置读取](../src/app/config.cpp)和[系统状态](../src/app/system.h) |
| [`src/input/`](../src/input/) | [全局手势](../src/input/mouse.cpp)、[投影输入映射](../src/input/input.h)和[停靠悬停](../src/input/dock_hover.h) |
| [`src/window/`](../src/window/) | [共享捕获与视图生命周期](../src/window/surface.cpp)、[原窗隐藏与异常恢复](../src/window/veil.cpp) |
| [`src/graphics/`](../src/graphics/) | [窗口捕获](../src/graphics/capture.cpp)、[渲染](../src/graphics/render.cpp)和[着色器](../src/graphics/plane.hlsl) |
| [`src/scene/`](../src/scene/) | [投影与拾取](../src/scene/plane.h)、[物理效果](../src/scene/motion.cpp)和[空间布局](../src/scene/layout.cpp) |
| [`src/ui/`](../src/ui/) | [指南](../src/ui/help.cpp)、[玩法菜单](../src/ui/menu.cpp)、[托盘](../src/ui/tray.h)和程序资源 |

## 本地验证

从根目录运行以下命令。默认使用增量构建，生成文件和依赖缓存放在 `build/`。单独运行 `run-headless.ps1`、`guide.ps1`、`input.ps1`、`config.ps1` 或 `recovery.ps1` 时，只编译对应测试需要的模块。配置测试在临时目录读取样例，保留 `build/config.json`。

```powershell
powershell -File .\build.ps1 -Stage
powershell -File .\tests\run-headless.ps1
powershell -File .\tests\guide.ps1
powershell -File .\tests\display.ps1
powershell -File .\tests\input.ps1
powershell -File .\tests\config.ps1
powershell -File .\tests\recovery.ps1
```

`-Stage` 将 EXE 写到 `build/SpinAny.exe`，保留根目录的发行包。`run-headless.ps1` 检查几何、运动、托盘通知解析和缩放滚轮目标。`guide.ps1` 在独立桌面验证键盘导航，并模拟 DPI、显示设置或任务栏工作区变化，检查指南仍处于工作区内且保留焦点。`input.ps1` 在独立桌面验证拖动取消和滚轮转发，包含模拟 Chromium 命中检查的窗口被遮挡时的转发，以及原窗口状态恢复。这两项测试不向当前桌面发送输入。`recovery.ps1` 用不可见的测试窗口验证临时回正、异常退出和应用无响应时的恢复。`tests/run.ps1` 还会运行捕获、渲染和 WebView2 集成测试，需要交互式 Windows 桌面及 WebView2 Runtime。WebView2 SDK 只在测试中使用，缺失时从 NuGet 下载到本地。

`display.ps1` 在独立桌面验证托盘启动重试的成功与超时路径，并模拟显示设置变化和菜单打开期间移除视图，检查控制器是否释放相应视图并关闭失效的菜单。它也会模拟系统报告的独占全屏状态，验证没有托管窗口或前台切换事件时，SpinAny 仍能通过 Windows 定时器恢复手势。

[`tests/desktop/`](../tests/desktop/) 下的真实桌面脚本会操作系统鼠标和键盘。请先退出 SpinAny，再在空闲且未锁定的桌面上运行。默认使用根目录 EXE。`verify-chrome.ps1` 和 `verify-multi.ps1` 支持 `-Stage`，分别检验 Chrome 滚轮转发和多窗口交互，包括后台缩放是否保留当前焦点与层级。Chrome 脚本还支持 `-WheelOnly`，只测投影滚轮及其映射点被遮挡的情况。

修改停靠行为时，可运行 `tests/desktop/verify-dock.ps1 -Stage` 检查新构建。重点检查鼠标停在唤出点仍保持展开、切到相邻卡片后正确切换、悬停保留键盘焦点、点击展开的原窗才转移焦点，以及离开后按延时收起。

## 标签构建

[`Windows x64`](../.github/workflows/windows.yml) 工作流在 `main` 推送和 PR 上执行上述本地验证命令。打标签前更新 `VERSION`，标签需与版本一致，例如 `VERSION` 为 `0.1.1` 时使用 `v0.1.1`。通过的标签构建会将 EXE 和许可证上传到对应的 Actions 运行页面。GitHub Releases 由维护者单独发布。

[使用手册](guide.md)保留了完整操作说明、历史测试和已知限制。
