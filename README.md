# 页航 · WeRead Voyage

在 Kindle Voyage 上从 KUAL 全屏打开微信读书，用两侧 PagePress 翻页。网页负责扫码登录、正文排版和阅读进度。页航复用固件自带的 WebKit，无需微信读书 Skill、API Key 或 KOReader。

**当前版本为真机测试预览版。** Voyage 5.13.6 已在 preview.2 的「no framework」模式验证保留登录、打开阅读、PagePress 和退出。第一次出现的正文排版异常，在重新打开后看起来恢复正常。官方底栏显示时曾出现按键不翻页。preview.3 针对这两种表现调整了界面。

## 安装

1. 下载预览安装包并解压。[下载 ZIP](https://github.com/0xmatrix0/weread-voyage/releases/download/v0.1.0-preview.9/weread-voyage-preview.zip)
2. 用 USB 连接已越狱、已安装 KUAL 的 Voyage，将 `extensions/weread-voyage/` 复制到 Kindle 磁盘根目录的 `extensions/` 下。
   从旧预览版升级时合并覆盖扩展文件即可，保留自己的设置文件。无需卸载，卸载会清理本地会话。
3. 安全弹出设备，选择 **KUAL → 页航 → 打开微信读书**。按网页提示扫码即可阅读。

如果旧版在选择「使用系统兼容窗口」后无法启动，覆盖升级并重新打开 KUAL，再选「打开微信读书」。每次启动都优先尝试 GTK。精简模式切换兼容窗口时，页航会先恢复原生界面。

## 阅读和退出

[预览阅读菜单、亮度面板和兼容窗口](https://github.com/0xmatrix0/weread-voyage/releases/download/v0.1.0-preview.9/interface-preview.png)

| 操作 | 用法 |
|---|---|
| 常规阅读 | 「打开微信读书」保留原生界面，在全屏窗口访问[微信读书 Kindle 网页](https://ink.weread.qq.com)。 |
| 精简模式 | 「no framework」临时停止原生 GUI，退出时恢复。建议先体验常规模式，再用同一本书对照效果。 |
| 阅读菜单 | 在 GTK 阅读页，轻点屏幕上方 **1/5** 的任意横向位置即可打开菜单。微信读书的底栏默认由网页控制。想收起它时可点「隐藏底栏」，成功后点「恢复底栏」可还原。底栏显示时仍可用 PagePress 翻页，选字或打开目录、字体等弹窗时暂停。 |
| 刷新本页 | 正文空白或加载停滞时，轻点书页顶部 **1/5**，点菜单底部左侧的「刷新本页」。书页还没被识别时，可点右上角「菜单」打开同一菜单。GTK 会在当前窗口重新加载这个网址，继续使用原登录会话。 |
| 电量 | 打开 GTK 阅读菜单，菜单右上显示电量百分比和电池图标。每次打开菜单时更新，收起菜单后继续全屏阅读。 |
| 前光亮度 | 轻点书页顶部 **1/5**，选择「亮度」。常规 GTK 模式请求 Kindle 原厂快捷设置，调好后可点面板外收起。若原厂面板未出现，可直接使用页航的亮度条。`no framework` 会停用原厂面板，由页航显示黑白亮度条，可点选、拖动或用两端的「−」「＋」逐档微调。系统范围为 0–24 档，0 是 Voyage 的最低亮度。 |
| 翻页 | GTK 默认在识别到书页时映射 PagePress。对照系统传键时，将扩展目录中的 `pagepress.mode` 写为 `native` 并重开；已有显式设置会保留。 |
| 回到首页 | 阅读中选「退出阅读」。若触屏菜单无法使用，连接 USB，在 `extensions/weread-voyage/` 新建 `exit.request` 文件，再安全弹出。 |

**扫码或选书时，点右上角「菜单」，再点「退出阅读」即可回到 Kindle 首页。**打开书后按钮会消失，轻点书页顶部 **1/5** 即可唤出同一个菜单。选字或打开网页弹窗时，小按钮会再次出现。

首选窗口由随包的小型 ARM 程序调用系统 GTK2 和 WebKitGTK 创建。启动器把程序复制到系统的临时执行目录，适配 USB 存储挂载为 `noexec` 的固件。阅读页不预留顶栏高度，菜单叠加在书页上。若网页加载失败，可以重试、退出或选择「使用系统兼容窗口」。若启动后看到「页航 / WeRead Voyage」和「兼容阅读窗口已就绪」，说明已进入 Mesquite。该模式保留网页原工具栏和系统传键。扩展目录的 `last-launch.txt` 记录实际使用的后端。常规模式和精简模式在使用同一窗口实现时共用登录状态。GTK 与 Mesquite 各自保存 Cookie，首次切换可能需要扫码。

## 真机测试与开发

想验证是否改善漏翻，可在同一本书中用触屏、映射 PagePress 和系统传键分别翻 50 次，记录首击成功、补点和重复翻页。启用诊断、恢复首页、卸载以及完整对照步骤见[真机测试说明](docs/device-test.md)。[首版开发计划](docs/development-plan.md)

从干净的仓库副本运行以下命令。打包使用 Python 3 和 POSIX shell；完整本地测试还使用 Node.js、C 编译器和可选的 Chromium 浏览器。

```sh
./scripts/test.sh
python3 scripts/build_package.py
```

安装包生成在 `dist/weread-voyage-preview.zip`。仓库携带可重建的 ARM 宿主；修改 C 实现后，用 Zig 0.13.0 运行 `sh native/build.sh` 再打包。

## 技术参考

- [WebLaunch](https://github.com/PaulFreund/WebLaunch) 提供 Mesquite 内容窗口和持久化 Cookie 的参考。
- [FullMesquite](https://github.com/mitchellurgero/kindle-kual-fullmesquite) 展示了精简模式下启动浏览器及恢复原生界面的尝试。
- [KOReader 的 Voyage PagePress 适配记录](https://github.com/koreader/koreader/pull/16304) 记录了原生框架运行时压感键的启用条件。
