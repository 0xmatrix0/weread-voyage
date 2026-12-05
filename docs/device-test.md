# 页航 · 首版真机测试说明

预览包面向已越狱、已安装 KUAL 的 Kindle Voyage。以下场景供实体设备集中验收。已完成的开发环境检查见文末。

## 安装与启动

1. 下载 `weread-voyage-preview.zip`。[GitHub Releases](https://github.com/0xmatrix0/weread-voyage/releases)
2. 用 USB 连接 Kindle，将 ZIP 解压，把其中的 `extensions/weread-voyage/` 放到 Kindle 磁盘根目录的 `extensions/` 下。确认存在 `extensions/weread-voyage/menu.json`，避免多套一层目录。
3. 安全弹出 Kindle，回到设备首页，打开 KUAL，进入页航的菜单后选择「打开微信读书」。
4. 在出现的微信读书官方页面扫码登录，打开一本书。在 GTK 模式下，退出时轻点顶边的「菜单 / 退出」，在页航菜单中选择「退出阅读」。若使用兼容的 Mesquite 后端，仍使用微信读书原有工具栏，可见的原生顶部控件和退出路径需以实机为准。
5. 常规模式能够正常退出后，再从 KUAL 启动「no framework」测试精简模式。两种模式都应回到 Kindle 首页。KUAL 的「Exit · 返回首页」可直接退出 KUAL。

## PagePress 输入路径

GTK 默认使用 `mapped`，并尊重 Kindle 设置中的 PagePress 开关。要测试系统直接传键，先退出阅读并连接 USB，在 `extensions/weread-voyage/` 中新建纯文本文件 `pagepress.mode`，只写一行 `native`。重启阅读窗口后生效。改回 `mapped` 或删除该文件可恢复默认。

GTK 宿主的 `mapped` 模式在确认设备唤醒、阅读窗口聚焦且书页可翻动时优先直接读取 Voyage 的 FSR 压感输入。若无法接管设备输入，则尝试通过 X11 的 PageUp/PageDown 键适配。Mesquite 兼容后端沿用系统原生传键，保留触屏与网页原工具栏。测试时应记录实际采用的路径。

## 测试场景

记录日期、Kindle 型号、固件版本和 ZIP 下载时的 Release 版本。对每个场景记录通过、失败或未测试，失败时记录使用的启动模式、输入路径、出现的现象和复现步骤。

| 场景 | 操作与预期 |
|---|---|
| 启动和会话 | 常规模式打开页面、扫码、开书，重复启动应聚焦同一窗口。使用同一后端时，退出重开及切换启动模式后，仍有效的登录会话应保留。切换到 Mesquite 兼容窗口可能需要首次扫码。 |
| 阅读菜单 | 打开一本书后轻点屏幕上方，依次测试书架、目录、更多、退出阅读。检查底栏隐藏后书页末行可见，更多可临时恢复原工具栏，点菜单外只收起菜单而不翻页。Mesquite 兼容后端会保留官方底栏，记录实际采用的后端、顶部控件是否可见和退出结果。 |
| 翻页对照 | 同一本书用触屏、`native`、`mapped` 各翻 50 次，覆盖左右两侧、上一页和下一页，记录一次成功、必须补点、一次翻多页的次数。长按、菜单展开、离开书页时检查有无误翻。 |
| 精简模式 | 提前开启诊断，在相同书目和输入路径下重复与常规模式相同的翻页次数，记录漏翻、首页恢复时间、可用内存及浏览器进程重启情况。如果固件无法运行精简模式，应自动恢复首页。 |
| 网络和登录 | 阅读中断网再联网，观察错误页能否返回或退出，恢复网络后能否继续阅读。若网站发生登录提示或自动刷新，记录时间与结果，确认菜单和翻页仍可用；没有复现时记录观察时长。 |
| 休眠和退出 | 测休眠唤醒、正常退出、断网启动和 USB 退出。每次返回首页后打开一本 Kindle 原生书，检查触屏、两侧 PagePress 与电源键。若有可用的设备终端或 SSH，可另外结束本次阅读窗口的进程，检查监督程序是否自动恢复首页。 |

## 诊断与恢复

- **USB 退出（preview.2 起）**：连接 Kindle 到电脑，在 `extensions/weread-voyage/` 新建名为 `exit.request` 的文件（可为空，文件名不要带 `.txt`），或将[退出请求文件](https://github.com/0xmatrix0/weread-voyage/releases/download/v0.1.0-preview.2/exit.request)复制到该目录，然后安全弹出设备。扩展检测到请求后会退出并清理它。此操作保留登录会话。
- `last-launch.txt` 自动记录最近一次启动的实际后端和输入方式。若看到官方底栏或按键无反应，查看 `backend=gtk` 或 `backend=mesquite`；`fallback` 和 `gtk_probe_status` 可帮助定位为何切换窗口。收集该文件无需提前开启日志。

- 需要采集日志时，先退出阅读，通过 USB 在扩展根目录创建空文件 `diagnostics.enable`。再次启动并复现问题后，退出阅读并取回同目录的 `diagnostics.log`。删除 `diagnostics.enable` 关闭诊断。
- 记录屏幕现象、发生时间、当前启动模式、PagePress 模式以及最近的操作。诊断日志用于输入、进程、内存及恢复路径分析，反馈时请勿附上扫码凭据、Cookie、笔记或阅读正文。
- GTK 输入日志包含 `evdev-grabbed`、`evdev-released` 与方向记录 `evdev`（直接压感输入）、`x11-mapped`（按键适配）或 `x11-system`（系统输入路径）。记录休眠唤醒、菜单收起后的首击是否成功，便于判断路径切换时有无漏翻。
- 如阅读退出后未恢复首页，已有设备终端或 SSH 通道时可执行下面的恢复入口。保留扩展目录以便恢复脚本运行，并将此次现象记录为失败。

  ```sh
  sh /mnt/us/extensions/weread-voyage/bin/exit.sh --recover-only
  ```
- preview.2 优先使用屏幕上的退出按钮或 USB 请求。也可尝试在 8 秒内短按电源键 3 次，每次间隔约 2.2–2.5 秒。部分固件仍可能无法触发。一台 5.13.6 设备在 preview.1 上没有响应三次短按，使用者通过长按电源键约 7 秒、并重启后回到首页。

## 卸载

先完成退出并确认原生首页可用。通过 USB 在扩展根目录创建空文件 `uninstall.request`，安全弹出 Kindle 后，在 KUAL 的「页航」分组点击「Exit · 返回首页」，等待提示 `WeRead: uninstall complete`。脚本成功后会删除请求文件，再连接 USB 并删除整个 `extensions/weread-voyage/`。如果请求文件仍在，请保留扩展目录并重新执行 Exit 尝试清理。

也可以在设备终端或已有 SSH 通道中执行相同的卸载入口。

```sh
sh /mnt/us/extensions/weread-voyage/bin/uninstall.sh
```

卸载会清理页航的本地应用注册、GTK 宿主创建的 Cookie 及其私有证书缓存（`/var/local/weread-voyage/certman`），下次安装可能需要重新扫码。Kindle 系统证书库与撤销记录保留。

## 开发环境的验证范围

- preview.2 在 Linux 的 `noexec` 挂载上放置模拟宿主，确认源文件无法直接执行；通过常规启动入口从临时目录启动后，`last-launch.txt` 记录 `backend=gtk`，`exit.request` 能关闭该会话。
- preview.2 的 GTK2/WebKitGTK1 图形测试在合成页面拦截全部触摸事件时，仍能操作页航原生菜单、翻页和退出。1080 × 1440 的虚拟屏幕中，64 像素的顶栏使网页视口保持 1080 × 1376，开合菜单不会再缩放书页。
- 在独立的 Linux 图形环境中，用 GTK2、WebKitGTK1 和合成 HTTPS 阅读页走通跨域重定向、折叠底栏、打开书架和目录、显示原工具栏以及从顶部菜单退出。浏览器自动化另外覆盖选字、弹窗、布局变化和匹配失败时保留底栏。
- 用 QEMU 在虚拟显示器上运行 ARM 宿主，加载 Voyage 5.13.6 的 GTK、WebKit、libsoup 和 Certman 系统库。合成阅读页走通 HTTPS 跳转、工具栏和映射按键；另用隔离的证书测试数据验证有效、过期、未知签发者、主机名错误和吊销等情况。测试环境使用替代字体。安装包不包含亚马逊固件、字体或测试证书。
- 使用固件原有信任库访问真实的微信读书入口，已加载匿名登录页面，并在虚拟屏幕上检测到二维码。此次验证到二维码显示为止，没有使用个人账号扫码。
- 用临时状态目录和模拟 Kindle 系统服务测试 KUAL 启动、重复进入、两种退出、休眠事件、兼容窗口切换及监督进程异常退出后的恢复。
- preview.1 的单台 Voyage 5.13.6 真机反馈已确认扫码、开书、触屏前后翻页，手感改善尚无计数对照。该设备的底栏折叠、PagePress 和菜单退出均未通过。preview.2 的实机表现、休眠恢复和精简模式内存收益待测。
