# 龙泡泡桌面指针 · LongPaopao Cursor

一款极低占用的 **Windows 纯原生 C++20 桌面龙泡泡鼠标伴侣**——零 `.NET`、零 `WebView2`、零 GPU 渲染上下文（不创建任何 D3D/Vulkan/OpenGL 上下文），单文件仅 **~348 KB**，双击即用。

现已支持 **黍泡泡（Shu Bean）** 与 **年泡泡（Nian Bean）** 双角色右键一键热切换，使用纯 CPU AVX2 8 路 SIMD 真 3D 解析 SDF（有向距离场）实时渲染，兼具圆润立体手感、平滑解析抗锯齿、角色差异化动画特效与高刷游戏兼容性。

![黍泡泡全角度与 Q 版动作预览](docs/preview.png)

![年泡泡全角度与 Q 版动作预览](docs/preview_nian.png)

---

## 核心特性

* **纯原生极致轻量（Route 3+）**
  * **纯 C++20 + Win32 API**：官方独立发布版无需安装 WebView2、.NET 或任何外部 VC++ 运行库 DLL，单文件绿色便携运行。
  * **零 GPU 渲染上下文 / ~10–15 MB 内存**：纯 CPU 4 线程动态任务窃取 + AVX2 8 路分块圆锥步进渲染，不创建任何 D3D/Vulkan/OpenGL 上下文，不抢占游戏显存与渲染管线。
  * **极致低占用高刷**：支持 `30 / 60 / 120 FPS` 刷新率上限与高精度 `WaitableTimer` 帧节奏控制，并内置睡眠身体缓存与局部 `Zzz` 裁剪。在 Ryzen 9 7945HX 上实测（渲染耗时）：`204×204` 平均 **~1.60–1.66 ms/帧（600+ FPS 上限）**，`306×306`（150% DPI）平均 **~2.85–2.92 ms/帧（340+ FPS 上限）**，睡眠态平均 **~1.41–1.53 ms/帧**。
  * **平滑解析抗锯齿**：连续 3D `minDist` 解析外描边与暖白贴纸框 + SDF 次近材质平滑内缝线 + 切平面 4× 贴花抗锯齿。
* **双角色 3D 造型与性格化动作特效**
  * **黍泡泡（Shu Bean）**：温润雪白团子、黄→钴蓝渐变双叉角、右角乳白玉珠串、左角白绳与朱红布条、3 枚黄背刺、双侧灰稻田“X”格纹、深钴蓝祥云卷尾；温柔小碎步、粉彩彩虹冲刺、开心冒爱心、伸懒腰慢醒。
  * **年泡泡（Nian Bean）**：暖米白团子、朱红 V 字双叉角、4 枚朱红背刺、4 只朱红短脚、左角奶金珠 + 深红短绳 + 上金下红矩形符牌、环绕式朱红腰带配白色 `回纹`、双峰上扬火焰云尾、拽拽 `\ /` 淡紫眼与斜红眉；右键一键热切换（同步更新托盘图标与提示）。
  * **角色性格化差异动画**：
    * **涡轮冲刺（360° 真 3D 锚点绑定）**：黍泡泡拉出粉彩四色彩虹拖尾，年泡泡臀尾喷出**赛璐璐描边卡通烈焰与火星**，任意角度转弯紧贴臀尾不脱离；
    * **开心蹦跳**：黍泡泡柔和冒粉红爱心，年泡泡高频双弹跳并露出**俏皮小虎牙**与**描边小火苗**；
    * **睡觉 / 睡醒**：黍泡泡蓝紫 `Zzz` + 伸懒腰慢起，年泡泡**歪头靠在红辣椒抱枕上流口水睡** + 朱红 `Zzz` + 一蹦而起秒醒；
    * **拉长豆 / 点头 / 惊吓**：年泡泡拉长时带拽拽俯视半眯眼与外展胸爪，点头为干脆双点头，惊吓会先原地蹦起再压扁并冒朱红炸毛。
  * **完整丝滑状态机**：追逐移动 → 急停滑行缓冲 → 待机眨眼 → 犯困打盹 → 扭动趴下 → 睡觉 → 醒来；支持左/右键扑跳、拖拽前推、滚轮翻滚、**中键拉长豆**、轻柔抚摸开心、剧烈晃动惊吓、**涡轮加速 / 原速**双模式。
* **游戏与复杂桌面场景友好**
  * **纯 Raw Input 鼠标监听**：仅订阅鼠标 HID，**零键盘钩子、零进程注入**，兼容高回报率电竞鼠标与反作弊环境。
  * **默认不破坏原系统/游戏指针**：保留原始系统指针与游戏/软件自绘光标，不冲突、无崩溃丢指针风险。
  * **全屏/游戏自动静默**：自动检测独占全屏、无边框全屏游戏以及 FPS 光标区域锁定，自动隐藏窗口并释放开销；日常打字/按退格键隐藏系统光标时不会误消失。
  * **实用托盘开关**：尺寸（小/中/大）、追逐速度（涡轮加速/原速）、刷新率上限、**选字/输入时透明度百分比可调（100% / 80% / 60% / 40% / 25% / 15%）**、贴纸白边开关、截图/录屏隐身（`WDA_EXCLUDEFROMCAPTURE`），配置自动保存至同目录 `preferences.ini`（不写 C 盘）。

---

## 运行要求与快速使用

* **系统与硬件要求**：Windows 10（1803 及以上）或 Windows 11 **x64**，需支持 **AVX2** 指令集的处理器（2013 年后的主流 Intel/AMD 处理器均已支持）。

1. 前往 [Releases](https://github.com/leaf0329/longpaopao-cursor/releases) 下载 `ShuBeanCursorDesktop.exe`。
2. 直接双击运行，系统托盘会出现当前龙泡泡迷你图标：
   * **双击托盘图标**：暂停 / 恢复龙泡泡；
   * **右键托盘图标**：切换形象（**黍泡泡 / 年泡泡**）、调整尺寸、速度、帧率、选字半透明百分比、演示动作或退出；
   * **悬停托盘图标**：实时查看当前角色、帧率与单帧渲染耗时。

---

## 从源码构建

支持 **GNU Make（MinGW-w64 / MSYS2 / Clang / Linux 交叉编译）**、**CMake** 与 **MSVC PowerShell 脚本** 三种方式：

### 方式一：Make（MinGW-w64 / MSYS2 / Linux 交叉编译）

```bash
make
# 也可单独构建或运行基准测试：
# make desktop / make cli / make benchmark / make clean
```

### 方式二：CMake（MSVC / MinGW / Ninja / Visual Studio）

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

### 方式三：MSVC 一键脚本（Visual Studio 2022 Build Tools）

```powershell
.\build.ps1
```

构建产物位于 `build\`：
* `build\ShuBeanCursorDesktop.exe`：无控制台窗口的桌面主程序（双击即用）
* `build\ShuBeanCursor.exe`：命令行版，支持离线出图与性能基准测试：

```powershell
# 运行 100% DPI (204x204)、150% DPI (306x306) 与睡眠缓存渲染基准测试（加 --nian 测年泡泡）
.\build\ShuBeanCursor.exe --benchmark
.\build\ShuBeanCursor.exe --nian --benchmark

# 生成 12 宫格全角度 + Q 版动作预览图（加 --nian 生成年泡泡）
.\build\ShuBeanCursor.exe --preview-sheet .\build\preview_sheet.png
.\build\ShuBeanCursor.exe --nian --preview-sheet .\build\preview_nian.png
```

---

## 致谢与声明

* 桌面光标伴侣交互创意致敬 Bitan Paul（[@bitan_builds](https://x.com/bitan_builds)）的 *Cat Cursor* 概念，以及社区各开源原生实现带来的性能优化思路。
* 本项目为纯个人兴趣制作的**非商业同人开源小工具**，形象原型灵感源自《明日方舟》岁家龙泡泡（黍泡泡、年泡泡等）相关设定，相关角色版权归原版权方所有；代码部分采用 [MIT License](LICENSE) 开源。
