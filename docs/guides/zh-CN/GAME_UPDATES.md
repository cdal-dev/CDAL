<!-- translated from GAME_UPDATES.md @ 9028d558 -->
# 游戏更新时会发生什么

> 本页为自动翻译，以[英文版](../GAME_UPDATES.md)为准；发现错误请在 CDAL Discord 的 #help 中反馈。

简单来说：**玩家更新 CDAL 的数据，基于 CDAL 的模组作者什么都不用做。**

模组通过 `WorldSystem::sInstance` 等固定 ID 向 CDAL 查询地址。一次数据更新可以恢复多个模组的功能。部分修复会在后续更新中提供。

## 玩家

1. 安装一次 CDAL：[Install CDAL](../QUICKSTART.md#install-cdal)（英文；[玩家部分的中文版](QUICKSTART.md)）。不需要为每个模组重新安装。
2. 游戏更新后，你基于 CDAL 的模组会继续运行。刚更新时，在 CDAL 有新版本数据之前，可能有几个功能自动关闭。每个模组的其余部分照常工作。
3. 关闭游戏，双击 `bin64\CDAL` 中的 `Update CDAL.cmd`。它会下载并安装你的游戏版本对应的数据（[详情](../QUICKSTART.md#after-a-game-patch)）。
4. 如果[提示消息](../QUICKSTART.md#when-theres-no-data-for-your-game-version-yet)显示正在检查、正在发布、下载验证失败或状态未知，请稍后重试。发布通知会发到 Discord 的 `#updates` 频道。
5. 就这样。不用重装 CDAL，也不用更新你的模组。

想省掉第 3 步，就双击一次 `bin64\CDAL` 中的 `Keep CDAL updated.cmd`。之后 CDAL 每两小时检查一次，数据发布后会自动安装，并弹出 Windows 通知（[自动更新](../QUICKSTART.md#automatic-updates)）。

CDAL 的数据覆盖最新的游戏版本及之前的两个版本。在更旧的游戏版本上，你的模组仍能运行：CDAL 会通过扫描找到地址，首次启动较慢，也可能多关闭几个功能。更新游戏即可重新获得精确数据。如果你继续使用旧版本，[Older game versions](https://github.com/cdal-dev/CDAL/releases/tag/old-versions) 发布页提供该版本的精确数据。从 CDAL 0.11 起，`Update CDAL.cmd` 会自动安装，CDAL Companion 也可以在**设置**中添加任意版本的数据。

只有当某个模组页面要求时，才需要安装更新的 CDAL 版本，例如“Requires CDAL 0.7”。有新版本时，`Update CDAL.cmd` 会询问是否安装，只有你输入 `Y` 才会安装（[方法](../QUICKSTART.md#installing-a-newer-cdal-release)）。

想知道某个模组在新游戏版本上是否可用，请打开 [CDAL & BSX Hub](https://cdal-dev.github.io/status/)，查看 CDAL Discord 服务器 #mod-status 中的模组状态面板，或 [mods.md](../../reference/mods.md)。

Hub 分别显示下载状态和各项功能的兼容性。你可以在 **Enrolled Mods** 标签页查看兼容性。

## 更新日预期说明

游戏更新日的发布优先保证安全而非追求速度，因此通常会分阶段推出：

1. **首批数据更新。** CDAL 会自动匹配 ID。只有在下载并验证了玩家用的 ZIP 压缩包和 Studio 目录文件后，Hub 才会将数据标记为可用。
2. **隔离（`none`）的 ID 需要更多时间：** 当游戏补丁重写函数、调整结构体布局、改变调用约定或修改受保护代码时，失效的 ID 会暂时进入隔离（`none`），而不会靠猜测填入。这样可以避免模组崩溃或损坏存档，只会关闭受影响的单个功能。
3. **后续更新与 BSX 检查：** 其余 ID 会在维护者和贡献者验证后于后续数据更新中恢复，BSX 事件也会在针对新版本检查前保持锁定。后续更新发布后，重新运行 `Update CDAL.cmd`（或让 `Keep CDAL updated.cmd` 自动检查）即可。
4. **停用 ID：** 少数情况下，游戏会彻底删除或改变某处逻辑（`changed meaning`）。CDAL 会停用该 ID 并标明替代项。

想帮忙加快更新日的恢复吗？查看 [Helping on Patch Day](../../../CONTRIBUTING.md#helping-on-patch-day)（英文）。

## 模组作者

### 你要做的：什么都不用做

如果你的模组通过 CDAL ID 获取游戏地址：

1. 你不用重新构建模组，不用上传新文件，也不用改代码。它的 ID 不变；变的只是 ID 背后的地址，而这些来自 CDAL 的数据。
2. 刚更新时，CDAL 会按每个 ID 的字节特征码搜索游戏，自行重新找到大部分地址。暂时找不到的，只会关闭需要它的那个功能，你的模组日志会说明原因。
3. 玩家用 `Update CDAL.cmd` 安装已验证的数据。CDAL 找到某项功能所需的全部 ID 并通过相关 BSX 检查后，这项功能就可以恢复。
4. 状态面板会显示[已登记](ENROLL.md)模组的兼容性。如果你提供了 Discord 用户 ID，模组状态变化时机器人会提及你。

登记不会改变模组的工作方式，只会增加状态面板、[mods.md](../../reference/mods.md) 中的一行和提及。未登记的 CDAL 模组在更新后同样会继续工作。

### 需要你处理的情况

| 情况 | 你要做的 |
|---|---|
| 你的模组有自己的[地址包](../PACKS.md)（CDAL 没有 ID 的地址） | 在新游戏版本上运行地址包工具，并发布新的地址包文件：[PACKS.md 第 6 步](../PACKS.md#6-after-every-game-update)。在此之前，CDAL 会在游戏启动时扫描你地址包中的地址，所以大部分功能仍能工作。 |
| 游戏删除了某个功能用到的代码 | 这很少见。CDAL 会停用该 ID，状态面板显示该功能已关闭，该 ID 的说明会写明替代项。把该功能的代码改为使用替代项。CDAL Companion 的“检查”步骤会给出要用的代码。 |
| 你的模组修改游戏数据文件，或读取 CDAL 没有偏移 ID 的结构体字段 | CDAL 不涵盖这些。游戏更新后请像以前一样自行检查。 |
| 你想使用更新的 CDAL 版本中的东西 | 提高模组页面上的“Requires CDAL”版本（[What to ship](../MOD_AUTHORS.md#what-to-ship)）。 |

### 还没用上 CDAL？

[把你的 .asi 模组迁移到 CDAL，分步指南](PORTING_GUIDE.md)会带你完成。有三种方式：

- **用你的 AI 智能体移植：**[Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent)，或使用 [CDAL Companion](../STUDIO.md)，它会准备好一切并替你启动智能体。
- **请维护者替你移植：**[We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)。
- **自己移植：**[docs/agents/PORTING.md](../../agents/PORTING.md) 有每一步，CDAL Companion 会替你完成设置。

然后[登记它](ENROLL.md)。
