# 页航 · WeRead Voyage

在 Kindle Voyage 上从 KUAL 全屏打开微信读书，用两侧 PagePress 翻页。网页负责扫码登录、正文排版和阅读进度。页航复用固件自带的 WebKit，无需微信读书 Skill、API Key 或 KOReader。

**当前版本为真机测试预览版。** 已用 Voyage 5.13.6 系统库在模拟环境显示微信读书官方登录二维码，并用测试书页验证顶部菜单和映射翻页。实体 Voyage 上的压感键、休眠唤醒和精简模式内存收益待测。

## 安装

1. 下载预览安装包并解压。[下载 ZIP](https://github.com/0xmatrix0/weread-voyage/releases/download/v0.1.0-preview.1/weread-voyage-preview.zip)
2. 用 USB 连接已越狱、已安装 KUAL 的 Voyage，将 `extensions/weread-voyage/` 复制到 Kindle 磁盘根目录的 `extensions/` 下。
3. 安全弹出设备，选择 **KUAL → 页航 → 打开微信读书**。按网页提示扫码即可阅读。

## 阅读和退出

| 操作 | 用法 |
|---|---|
| 常规阅读 | 「打开微信读书」保留原生界面，在全屏窗口访问[微信读书 Kindle 网页](https://ink.weread.qq.com)。 |
| 精简模式 | 「no framework」临时停止原生 GUI，退出时恢复。建议先体验常规模式，再用同一本书对照效果。 |
| 阅读菜单 | 轻点屏幕上方可打开「书架、目录、更多、退出阅读」。「更多」可临时恢复划线、笔记、字体等官方控件。宿主只在识别出底栏、确认书页能用上腾出的空间后折叠它。 |
| 翻页 | 默认由系统传递 PagePress 事件。如需比较按键映射效果，在扩展目录放置名为 `pagepress.mode` 的纯文本文件，内容为 `mapped`，然后重新打开。 |
| 回到首页 | 阅读中选「退出阅读」。在 KUAL 中可用「Exit · 返回首页」。 |

首选窗口由随包的小型 ARM 程序调用系统 GTK2 和 WebKitGTK 创建。若网页加载失败，可以重试、退出或选择「使用系统兼容窗口」。Mesquite 兼容窗口保留网页原工具栏，顶部操作能力取决于固件。常规模式和精简模式在使用同一窗口实现时共用登录状态。GTK 与 Mesquite 各自保存 Cookie，首次切换可能需要扫码。

## 真机测试与开发

想验证是否改善漏翻，可在同一本书中用触屏、默认 PagePress 和映射模式分别翻 50 次，记录首击成功、补点和重复翻页。启用诊断、恢复首页、卸载以及完整对照步骤见[真机测试说明](docs/device-test.md)。[首版开发计划](docs/development-plan.md)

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
