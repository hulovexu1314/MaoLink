<p align="center">
  <img src="native/assets/brand.png" width="88" height="88" alt="MaoLink 猫咪图标">
</p>

<h1 align="center">MaoLink</h1>

<p align="center">
  <strong>简体中文</strong> · <a href="README.en.md">English</a>
</p>

<p align="center">
  <a href="#下载安装">下载 v2.7.0</a> ·
  <a href="CHANGELOG.md">更新日志</a> ·
  <a href="docs/features-2.7.0.md">新版指南</a> ·
  <a href="docs/windows.md">Windows 指南</a> ·
  <a href="android/README.md">Android 指南</a> ·
  <a href="docs/subscription-formats.md">配置示例</a>
</p>

**MaoLink 是一款适用于 Windows 和 Android 的第三方代理客户端。** 你可以免登录导入自己的订阅，也可以登录猫猫云同步节点、查看套餐余量。在概览页可切换节点、查看延迟和实时流量，或打开网络诊断。

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/windows-overview-zh-dark.png">
    <img src="docs/screenshots/windows-overview-zh-light.png" width="820" alt="Windows 连接概览，显示当前节点、延迟、路由模式、连接方式和实时速率曲线">
  </picture>
  <br>
  <sub>Windows 早期版本的连接概览。节点、延迟和流量均为演示数据。</sub>
</p>

## 下载安装

| 平台 | 下载 v2.7.0 | 如何选择 |
| --- | --- | --- |
| Windows x64 | [单文件 EXE](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink.exe) · [同版 ZIP](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink-2.7.0-windows-x64-standalone.zip) | 直接运行 `MaoLink.exe`。建议使用 Windows 10 21H1 或更新版本。 |
| Windows x64 | [完整解压版](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink-2.7.0-windows-x64.zip) | 功能与单文件版相同。完整解压后运行 `MaoLink/MaoLink.exe`。 |
| Android 9+ | [ARM64 APK](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink-2.7.0-android-arm64-v8a.apk) | 适合大多数近年的 Android 手机。 |
| Android 9+ | [通用 APK](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink-2.7.0-android-universal.apk) | 不确定架构时选这个版本，包含 ARM64、ARMv7 和 x86_64。 |

安装前可核对 [SHA-256 校验值](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/SHA256SUMS.txt)，全部文件见 [v2.7.0 发布页](https://github.com/hulovexu1314/MaoLink/releases/tag/v2.7.0)。

- **Windows 版本未签名。** 升级前从托盘退出 MaoLink，保留 `MaoLink.exe` 文件名。使用服务模式时，请按 [Windows 指南](docs/windows.md)核对服务版本。
- **Android 覆盖安装要求新旧签名相同，且版本代码不降低。** 两个 APK 均沿用本仓库 v2.6.0 的开发签名。卸载或清除应用数据会删除本机订阅、设置和备份。

## 2.7.0 新功能与修复

| 功能 | 使用方法与变化 |
| --- | --- |
| 1. 节点健康度 | Windows 右键、Android 长按节点，查看近 7 天可用率、延迟中位数和波动。同名订阅的历史分开保存。 |
| 2. 智能优选 2.0 | 可选稳健、均衡或灵敏。当前节点超时先复测，切换网络后重新评估。 |
| 3. 服务分流 | 在「设置管理 → 分流」为 AI、流媒体、开发、游戏和通讯指定出口。新选的节点即使名称不变，协议、地址或端口变化也会提示失效。 |
| 4. Android 按应用代理 | Android 10 及以上可在非严格 VPN 模式下仅代理或排除选中的应用。系统 VPN 锁定开启、名单为空或应用失效时，会阻止按此范围连接。 |
| 5. 订阅用量与到期提醒 | HTTPS 订阅返回有效的 `Subscription-Userinfo` 时，已用达 90% 或距到期不超过 7 天会提醒。单个异常字段不影响其余信息。 |
| 6. 从实时连接建规则 | 查看命中规则，按域名或 IP 创建规则，Windows 还支持程序名。确认时若连接会话已变更，需重新选择。 |
| 7. AI 与流媒体检测 | 在诊断页检查 ChatGPT、Claude、Gemini、YouTube、Netflix 和 Disney+ 的公开入口，区分登录提示、地区限制和超时等结果。 |
| 8. Android 快捷磁贴 | 在应用内完成首次 VPN 授权后，可从快捷设置面板连接或断开。解锁期间若订阅或连接发生变化，旧操作会取消。 |
| 9. 一键网络诊断 | 检查订阅、端口和网络保护，连接后可检查公网连通性。切换网络时清除旧结果。 |
| 10. 多订阅合并 | 在「订阅管理」合并 2 至 20 个来源的节点，去重并为重名节点编号。重新合并时，若手动固定的节点发生变化，会保留原快照。 |
| 11. 备份与历史恢复 | 普通订阅可手动备份，更新时自动保留旧配置。可恢复为独立副本，也可单独恢复全局自定义规则或服务分流。 |
| 12. 自定义首页 | 点概览右上角的调节图标，选择要展示的用量、曲线、套餐和快捷入口，随时恢复默认布局。 |

服务检测使用当前路由，结果仅反映当时的入口响应，无法确认账号权限、地区片库或付费播放。详见[新版指南](docs/features-2.7.0.md)和[更新日志](CHANGELOG.md)。

## 第一次连接

1. **导入订阅。** 打开「订阅管理」，登录猫猫云，或选择「链接或粘贴」「本地文件」。请准备自己的订阅链接、节点或配置文件。
2. **选择节点。** 在「节点选择」中选择分组，批量测速后手动选择节点，或使用自动选线。导入后显示「内核已就绪」仅表示可以测速，还需在概览页连接。
3. **在概览页连接。** 根据设备选择下方的连接方式。连接成功后，检查实际节点、延迟和收发速率。

### Windows

选择「系统代理」「TUN 模式」或「仅本地端口」，点「点击连接」。首次连接可选免安装的**用户模式**，或安装 Windows 服务并使用**服务模式**。TUN 需要可用驱动，以及服务模式或管理员权限。

如需阻止代理中断后的直连，请使用服务模式并保持「允许直连回退」关闭。严格保护会影响整台电脑，未经过代理的程序可能无法联网。用户模式连接会启用直连回退。

### Android

在「概览」点连接，按系统提示授予 VPN 权限。使用默认的严格保护时，Android 10 及以上还需在系统 VPN 设置中为 MaoLink 开启「始终开启 VPN」和「阻止无 VPN 的连接」。系统锁定开启后，即使退出应用也可能继续阻止联网。

Android 9 需要先在「设置管理 → 网络」开启「允许直连回退」。**任一平台开启直连回退后，代理异常时都可能暴露本机公网 IP。**

按应用代理的「仅选中」和「排除选中」要求关闭严格保护和系统 VPN 锁定。未纳入 VPN 的应用可能直连。

<p align="center">
  <img src="docs/screenshots/android-overview.png" width="29%" alt="Android 连接概览与 VPN 开关">
  <img src="docs/screenshots/android-nodes.png" width="29%" alt="Android 节点选择与批量测速">
  <img src="docs/screenshots/android-subscriptions.png" width="29%" alt="Android 订阅管理与本地文件导入">
  <br>
  <sub>Android 早期版本的演示截图 · 连接概览、节点选择、订阅管理。</sub>
</p>

## 如何自动选线

- **订阅带有自动组。** 选择 `url-test` 组，内核会按订阅指定的间隔和延迟容差选线。手动固定节点后，可点「恢复自动选择」。
- **订阅只有手选组。** 开启「智能优选」后，MaoLink 每 5 分钟结合本轮延迟与近 7 天稳定性评估候选节点。可选稳健、均衡或灵敏，当前节点超时会先复测。
- **只想排除部分节点。** 保存地区或名称关键词，自动选线会跳过匹配项，手选组仍可选用这些节点。

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/windows-nodes-zh-dark.png">
    <img src="docs/screenshots/windows-nodes-zh-light.png" width="820" alt="Windows 节点选择，展示智能优选、关键词过滤和 12 个示例节点的延迟">
  </picture>
</p>

## 配置与分流

- **订阅格式**支持 Clash / Mihomo YAML 与 JSON、兼容的 sing-box JSON、节点链接和 Base64 文本。单次导入上限为 12 MB。使用远程规则提供器或外部文件时，请先查看[格式限制与示例](docs/subscription-formats.md)。
- **规则模式**依次匹配自定义规则、服务分流和订阅规则。可按域名、关键词、IP 网段或 Windows 程序名选择代理、直连、拒绝或 SOCKS5 落地代理。严格保护使用全局代理，暂停分流。
- **服务分流**按常见域名匹配，可指定节点或分组。目标失效时，匹配该服务规则的请求会被拒绝。旧版按名称保存的节点需重新选择并保存，才能校验协议、地址和端口。
- **本地端口**默认为 `127.0.0.1:10090`，HTTP 与 SOCKS5 共用。选择「仅本地端口」时，需要在目标应用中填写该地址。
- **代理内核**默认使用 Mihomo v1.19.35。断开连接后，可在「设置管理 → 应用 → 开发者选项」试用 Concord v0.1.1+3。

## 隐私与反馈

MaoLink 不保存登录密码。Windows 使用当前用户的 DPAPI 保护本机订阅和会话，Android 使用由 Keystore 管理的密钥。登录、同步和查询套餐时，服务商仍能看到请求来源 IP。

**备份和合并快照可能含有节点凭据。** 删除原订阅或退出账号后，已有副本仍会保留。要彻底移除，请一并删除相关快照、恢复的副本和备份。本机备份无法用于跨设备迁移。

[提交问题](https://github.com/hulovexu1314/MaoLink/issues)时，请附上系统版本、MaoLink 版本、连接方式和复现步骤。**不要公开订阅地址、登录凭据或导出的配置**，Base64 文本也能还原出节点凭据。

## 从源码构建

Windows 和 Android 都依赖仓库外的 `../native-export/` 共享源码，单独克隆本仓库无法完成构建。只需使用客户端时，请直接[下载安装](#下载安装)。

| 平台 | 技术栈 | 构建入口 |
| --- | --- | --- |
| Windows | C++20、Qt 6 Widgets、CMake | [构建与自检](docs/windows.md#windows-源码构建与自检) · [解压版](build-native.ps1) · [单文件版](build-standalone.ps1) |
| Android | 原生 Java 界面、JNI、C++ | [构建与签名](android/README.md#在-windows-上构建) · [构建脚本](build-android.ps1) |

## 许可证

本仓库中 MaoLink 的原创代码和文档采用 [MIT + No Capture 许可证（MITNC-1.1）](LICENSE)。这是一份源码可用许可证。未被第 2 条排除的使用者可依条款商用、修改和再分发。再分发时请按第 1 条保留版权声明、完整许可文本、SPDX 标识 `LicenseRef-MITNC-1.1` 及相关署名和权利管理标识。

已发布的 [MaoLink 2.7.0](https://github.com/hulovexu1314/MaoLink/blob/v2.7.0/LICENSE) 仍适用发布时随附的许可。

第三方组件沿用各自的许可证。再分发说明见 [Qt 和内核许可说明](native/licenses/Qt-NOTICE.txt)及[许可文件目录](native/licenses/)。
