# 页航 · WeRead Voyage

页航是一个为已越狱的 Kindle Voyage 设计的 KUAL 扩展项目。目标是从 KUAL 一键全屏打开微信读书，让左右手都能用机身侧面的 PagePress 翻页，读完后回到 Kindle 原系统界面。

**项目状态：规划中。** 已在 Voyage 内置浏览器中使用网页扫码登录并阅读。首版将一次完成安装包，再集中上机测试和优化。详见[实现方案与开发计划](docs/development-plan.md)。

## 计划中的阅读体验

- 从 KUAL 打开[微信读书 Kindle 网页](https://ink.weread.qq.com)，隐藏地址栏和状态栏，让书页占满屏幕。
- 首次使用时在官方网页扫码登录，由系统 WebKit 管理 Cookie。无需开通微信读书 Skill 或配置 API Key。
- 用左右两侧的 PagePress 向前、向后翻页，保留网页原有的触摸操作。
- 阅读时隐藏菜单。轻点屏幕上方唤出「书架、目录、更多、退出阅读」；「更多」可临时展开网页原工具栏。
- KUAL 提供「打开微信读书」「no framework」「Exit · 返回首页」三个入口。阅读中退出时，两种启动模式都回到 Kindle 首页。

页航仅负责网页启动、窗口和输入适配。正文加载、字体渲染、排版和阅读进度均由微信读书网页处理。扩展复用 Voyage 自带的 WebKit，无需安装其他浏览器或 KOReader。

## 首版开发重点

1. 接入 KUAL 和系统 WebKit，实现全屏打开网页与可靠退出。
2. 验证左右两侧 PagePress 能否驱动网页翻页，处理单按漏翻、一次按压翻多页以及休眠唤醒后的输入恢复。
3. 对照触屏与 PagePress 的翻页表现。原厂浏览器中曾观察到连续翻约 5–8 页后需要多次点击，也偶尔出现登录过期提示，网页会自动刷新并恢复阅读。两种现象的原因仍待确认。

首个测试包将包含 `no framework` 入口，用于比较暂停原生界面后的可用内存和翻页表现。两种模式均沿用 WebKit 默认缓存策略，只维持一个阅读窗口。

## 技术参考

- [WebLaunch](https://github.com/PaulFreund/WebLaunch) — 通过 Kindle 的 Mesquite 网页应用框架打开无边框内容窗口，可参考其 KUAL 入口和 Cookie 配置。
- [FullMesquite](https://github.com/mitchellurgero/kindle-kual-fullmesquite) — 使用系统浏览器探索全屏运行和恢复原生界面的启动脚本。
- [KOReader 的 Voyage PagePress 适配讨论](https://github.com/koreader/koreader/pull/16304) — 关于原生框架运行时如何启用 Voyage 两侧压感翻页键的设备记录。
