<!-- translated from PORTING_GUIDE.md @ b232fa99 -->
# 把你的 .asi 模组迁移到 CDAL，分步指南

> 本页为自动翻译，以[英文版](../PORTING_GUIDE.md)为准；发现错误请在 CDAL Discord 的 #porting-help 中反馈。所链接的页面为英文，标明中文的除外。

本指南把一个 Crimson Desert 的 `.asi` 模组，从“自带字节特征码、每次游戏更新都会坏”变成“已基于 CDAL、经过测试、已登记、能撑过游戏更新”。移植本身用哪种方式由你选；之前和之后的步骤对每种方式都一样。BSX 插件和 BSX Lua 脚本有各自的指南（[BSX](../../../bsx/README.md)、[BSX Lua](../../../bsx/lua/README.md)）。

截图展示的是基础模式下的 CDAL Companion（英文界面），正在移植一个名为 Lantern Tweaks 的小示例模组。图中的橙色数字与正文中的数字对应。

## 对你来说有什么变化

现在你的模组可能用字节特征码（`48 8B 05 ?? ?? ?? ??`）查找游戏代码，并用 MinHook、SafetyHook 或 Detours 进行 hook。游戏一更新，特征码就不再匹配，你就得发布新版本。

使用 CDAL 后：

1. 你的模组在 `CrimsonDesert.exe` 中用到的每个位置都有一个固定的 **ID**，例如 `StatusComponent::ApplyStatDelta`。模组向 CDAL 请求 ID，就能得到当前运行的游戏版本中的地址。
2. 游戏更新时，CDAL 的数据更新一次，所有使用该 ID 的模组都能继续工作。**游戏更新时你不用重新构建或重新上传模组。**
3. 如果 CDAL 找不到某个 ID，你的模组只会关闭需要它的那个功能，并在日志中写一行。不会崩溃。
4. 你的 hook 经过 CDAL 的共享 hook 管理器，所以 hook 同一个函数的两个模组都能继续工作。

## 选择移植方式

| 方式 | 你要做的 | 适合你，如果 |
|---|---|---|
| **A. CDAL Companion** | Studio 扫描模组，在副本中设置好 CDAL，为每个 hook 给出要粘贴的代码，然后检查、构建并安装。 | 你想看到每一处改动，并且不使用 AI 智能体。截图按这种方式进行。 |
| **B. 你的 AI 编程智能体** | Claude Code、Codex、Cursor 或 Copilot 按 CDAL 为智能体制定的规则修改代码。你回答它的问题并审阅。 | 你已经在用 AI 智能体。 |
| **C. 手动** | 你自己按照移植流程及其做法操作。 | 你不想安装 Studio，或者构建方式不寻常。 |
| **D. CDAL 维护者** | 你分享源码；维护者负责移植、构建和测试。 | 你不想自己移植。 |

可以组合使用：例如用 Studio 扫描，让智能体移植，然后用 Studio 的“检查”和“构建”。

## 开始之前

你需要：

1. **装好 Ultimate ASI Loader 和 CDAL 的游戏**（[安装 CDAL](QUICKSTART.md)）。
2. **CDAL SDK**：[发布页](https://github.com/cdal-dev/CDAL/releases)上的 `CDAL-SDK-<version>.zip`，解压到游戏之外的单独文件夹，例如 `C:\CDAL-SDK`，不要解压到 `bin64`。它的 `tools` 文件夹中有 Studio 的命令行 `cdal-studio.exe`（[STUDIO.md](../STUDIO.md#the-command-line)）。
3. **你的模组源码**，以及带“Desktop development with C++”的 Visual Studio 2022 或其 Build Tools。只有构建好的 `.asi`？见 [Only have the .asi?](../STUDIO.md#only-have-the-asi)。
4. **方式 A（以及在 Studio 中的方式 B）需要：CDAL Companion**（下文称 Studio），同一发布页上的 `CDAL-Companion-<version>-setup.exe`（[Install](../STUDIO.md#install)）。
5. **方式 B 需要：你的 AI 智能体**，已安装并登录。

先备份源码或提交一次。Studio 在副本中工作，但智能体或你自己的修改会改动你的文件夹。

## 第 1 步：扫描你的模组

扫描会读取你的源码，不做任何改动，并在 CDAL 中查找模组用到的每个游戏地址。

**用 Studio：** 启动 CDAL Companion，在 **用我的 AI 智能体移植** ①（方式 B）或 **自己移植，不用 AI** ②（方式 A）下选择你的模组文件夹，或把文件夹拖到窗口上。如果顶部有提示说这台电脑上有需要修复的地方，先点击 **告诉我**。

![基础模式下 CDAL Companion 的主页，有三种迁移到 CDAL 的方式](../img/porting/studio-home.png)

**不用 Studio：** 在 SDK 中运行 `tools\cdal-studio.exe scan <your mod's source> -o cdal-port-scan.md`，或在它的 `python` 文件夹中运行 `python -B -m cdal_tools port-scan <your mod's source> -o cdal-port-scan.md`。

![移植页面：4 个地址中有 2 个在 CDAL 中，1 个已从游戏中消失，1 个尚未收录到 CDAL](../img/porting/studio-port.png)

结果分四部分：

1. **在 CDAL 中：** ① 有 CDAL ID 的地址。直接移植即可。
2. **尚未收录到 CDAL：** ② 游戏中仍有这段代码，但 CDAL 没有 ID。第 2 步处理这些。
3. **已从游戏中消失：** ③ 你的字节对应当前游戏中已不存在的代码。无论是否使用 CDAL，模组的这一部分都已无法工作；第 3 步会说明改用什么。
4. **hook 或补丁调用：** ④ 每个要改用 CDAL hook 的 MinHook、SafetyHook、Detours 或 `VirtualProtect` 调用。

在 Studio 中还要输入你的模组名称，与玩家所知的一致 ⑤。它会成为每个 hook 的所有者。

## 第 2 步：处理 CDAL 没有的地址

| 这个地址是 | 这样做 |
|---|---|
| 其他模组也可能用到的东西：常见函数、单例、结构体偏移 | **申请 CDAL ID**（[REQUEST_IDS.md](../REQUEST_IDS.md)）。在 Studio 中：**尚未收录到 CDAL** 下的 **查找并申请 ID**。 |
| 只有你的模组需要的东西：你打补丁的那条指令、一长串位置 | **放进你模组的地址包**（[PACKS.md](../PACKS.md)）。 |

等待 ID 期间，先移植其他所有内容。需要它的功能会保持关闭并写一行日志；ID 加入后，再把它加到该功能中（[Getting a new ID](../MOD_AUTHORS.md#getting-a-new-id)）。

## 第 3 步：移植代码

无论选哪种方式，结果都遵循同样的规则（[AGENTS.md](../../../AGENTS.md#the-rules) 附有理由）：

- `DllMain` 只检查自己是否运行在 `CrimsonDesert.exe` 中，并启动一个线程。CDAL 在该线程中启动。
- 每个功能调用一次 `require()`，列出它用到的每个 ID。失败时只有该功能关闭，并写一行日志。
- 代码中不再残留任何游戏地址、RVA 或字节特征码。
- 对游戏代码的每个 hook 和补丁都通过 CDAL 的 hook，以你的模组名称为所有者。
- 构建定义 `CDAL_SHARED`，链接 `cdal.lib`，并且从不附带 `cdal.dll`。

### 方式 A：用 CDAL Companion

在移植页面，打开 **下一步：移植** 下的 **不使用智能体**，点击 **替我设置**。Studio 会创建副本 `<your folder>-cdal`，在其中设置好 CDAL 的启动和构建，并打开 **检查**。之后 **剩余待移植** ① 会列出你代码中的每个位置及要粘贴的代码 ②；保存文件后，该项会自动勾选 ③。详情见 [Next: port it](../STUDIO.md#next-port-it)。

![“替我设置”之后的检查页面：还有四个位置待移植，每个都附有要粘贴的代码](../img/porting/studio-check-todo.png)

在 `cdal_port::require("Feature", …)` 中用玩家认得的词给每个功能命名，例如 `"Half damage"`：这个名字会出现在你的日志和状态面板上。

### 方式 B：用你的 AI 智能体

在 Studio 中：在移植页面打开 **使用 AI 智能体**，点击你的智能体对应的按钮。不用 Studio：把 SDK 解压到模组文件夹中作为 `third_party/cdal-sdk/`，并让智能体按照 `third_party/cdal-sdk/AGENTS.md` 移植模组。在它修改代码之前，检查它给出的功能和 ID 表，并像审阅任何拉取请求一样审阅结果。确切的请求见 [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent)。

在 Studio 中，Claude Code 和 Codex 会在它们自己的 **CDAL port** 窗口里移植：请在那里回答智能体。Studio 只是在旁观察（[Next: port it](../STUDIO.md#next-port-it)）。

### 方式 C：手动

按照 [PORTING.md](../../agents/PORTING.md) 进行，它同时为智能体和人编写：把 SDK 加入构建，把启动移到线程中，把每个地址对应到 ID，每个功能一个 `require()`，并按做法替换每个 hook、补丁和查找。[examples/hello_cdal](../../../examples/hello_cdal/hello_cdal.cpp) 和 [examples/shared_hooks](../../../examples/shared_hooks/shared_hooks.cpp) 是可以照抄的完整模组。

### 方式 D：由 CDAL 维护者移植

在 Studio 中，点击 **请 CDAL 维护者来移植** 下的 **打开表单**，或使用 GitHub 上的 **Port my mod** 表单，或在 Discord 上询问。分享源码；你会收到测试过的版本，未经你同意不会发布任何内容（[We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)）。然后从[第 6 步](#第-6-步在游戏中测试)继续。

## 第 4 步：检查移植

**用 Studio：** 点击 **检查**。每次保存时它都会检查 CDAL 的规则，所以把它开在编辑器旁边。修好每条红色的行；当它显示 **可以发布** ① 时，第 3 步的规则就都满足了。**用于你的模组页面和 README** ② 会给出第 7 步要用的“Requires CDAL x.y”这一行。

![移植后的检查页面：没有待移植内容，所有检查通过，模组页面用的那一行，以及“构建”按钮](../img/porting/studio-check-done.png)

**不用 Studio：** 运行 `tools\cdal-studio.exe check <your port>`。使用智能体时，让它填写 [AGENTS.md](../../../AGENTS.md#done-means) 中的“Done means”清单并运行这项检查。

## 第 5 步：构建并放入游戏

**用 Studio：** 在 **检查** 页面点击 **构建** ③，然后点击 **放入游戏** ④。Studio 会把模组复制到 `bin64`，并先把同名的旧文件移到 `bin64\CDAL\backup\mods`。文件名不同的旧版本需要你自己移走。

**不用 Studio：** 照常构建（Release，x64），把 `.asi` 复制到 `bin64`，或运行 `tools\cdal-studio.exe build <your port> --install`。

绝不要把 `cdal.dll` 复制到你的输出或模组压缩包中：玩家会为所有模组安装一次 CDAL。

## 第 6 步：在游戏中测试

1. 确认未移植的旧版本不在 `bin64` 中。
2. 在 Studio 中打开 **实时日志**（从“检查”页面进入），或在游戏后查看 `bin64\CDAL\hooks.log`，或运行 `tools\cdal-studio.exe hooks --owner "Your Mod"`。
3. 启动游戏，读取存档，把每个功能用一次。
4. 在日志中，你的每个 hook 都有一行带 `owner=<your mod's name>` 的 `hook` ①，并且没有任何 `refused` 行 ②提到你的模组。拒绝会写明原因：该 ID 在此游戏版本上没有地址，或与另一个模组冲突（会写出那个模组）。

   ![跟踪 hooks.log 的实时日志：带有所有者和链的 hook](../img/porting/studio-livelog.png)

5. 你的模组自己的日志（由 Studio 设置的移植为 `<YourMod>.asi.cdal.log`）以 `CDAL <game version>` 开头。只有在等待新 ID 的功能上出现“off”行才是正常的。
6. 如果另一个模组和你的 hook 了同一个函数，同时运行两者。`hooks.log` 会把它们显示在一条链中，例如 `chain: Other Mod(0) > Your Mod(0)`。
7. 如果遇到阻碍或想要反馈，请把 `CDAL\hooks.log` 和你的模组日志发到 Discord 的 #porting-help。

如果游戏崩溃，请把 `bin64\CDAL\crash-<date>-<time>-<number>.txt` 附到你的报告中（[REPORTING.md](../REPORTING.md)）。

## 第 7 步：发布

1. **只发布你的模组**（`.asi`，有设置文件的话也带上），绝不要附带 `cdal.dll` 或 `CDAL\` 文件夹。
2. **写明它需要哪个 CDAL**：把第 4 步得到的那一行放进你的说明和更新日志（不用 Studio 时见 [What to ship](../MOD_AUTHORS.md#what-to-ship)）。
3. **在 Nexus Mods 上**，把 CDAL 添加为新文件的依赖（[On your Nexus Mods page](../MOD_AUTHORS.md#on-your-nexus-mods-page)）。
4. 如果某个功能在等待新 ID，说明它需要哪个 CDAL 数据。
5. 把你最后一个不带 CDAL 的文件移到 **Old versions**。

## 第 8 步：登记

登记会把你的模组放上模组状态面板，让大家看到它在每次游戏更新后是否仍然可用。在 Studio 中点击 **登记**，检查名称 ① ②，然后把它复制的登记码 ③ 粘贴到 Discord 表单中。不用 Studio 时只需一条命令。[登记模组](ENROLL.md)两种方式都有。

![登记：从源码读出的功能、它们在当前游戏上的状态，以及登记表单按钮](../img/porting/studio-enroll.png)

## 游戏更新之后

你什么都不用做，除非你的模组有自己的地址包，或用到了游戏删除的代码。新数据发布后，玩家运行 `Update CDAL.cmd` 即可。[游戏更新时会发生什么](GAME_UPDATES.md)涵盖所有情况。

## 获取帮助

- **移植问题：** Discord 的 #porting-help，附上你的扫描结果或 Studio 的检查清单，以及 `CDAL\hooks.log`。
- **ID 申请：** 带 ID request 标签发到 #porting-help，或使用 GitHub 上的 **Request an ID** 表单。
- **请人替你移植：** **Port my mod** 表单（[We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)）。
- **出了问题：** `bin64\CDAL` 中的 `Collect report.cmd`（[REPORTING.md](../REPORTING.md)）；Studio 的问题请用 **设置** > **生成错误报告**（[STUDIO.md](../STUDIO.md#when-something-goes-wrong)）。

进一步了解：[MOD_AUTHORS.md](../MOD_AUTHORS.md) 解释规则和 hook 管理器，[STUDIO.md](../STUDIO.md) 介绍 Studio 的每个界面，[docs/agents/API.md](../../agents/API.md) 介绍每个函数。
