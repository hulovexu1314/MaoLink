<p align="center">
  <img src="native/assets/brand.png" width="88" height="88" alt="MaoLink 猫咪图标">
</p>

<h1 align="center">MaoLink</h1>

<p align="center">
  <strong>简体中文</strong> · <a href="README.en.md">English</a>
</p>

<p align="center">
  <a href="https://github.com/hulovexu1314/MaoLink/releases/latest">下载最新版</a> ·
  <a href="docs/windows.md">Windows 指南</a> ·
  <a href="android/README.md">Android 指南</a> ·
  <a href="docs/subscription-formats.md">配置示例</a>
</p>

**MaoLink 是一款适用于 Windows 和 Android 的第三方代理客户端。** 你可以登录猫猫云同步节点、查看套餐余量，也可以免登录导入自己的订阅。连接后，在概览页就能看到当前节点、延迟和实时流量，还可以随时切换节点。

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/windows-overview-zh-dark.png">
    <img src="docs/screenshots/windows-overview-zh-light.png" width="820" alt="Windows 连接概览，显示当前节点、延迟、路由模式、连接方式和实时速率曲线">
  </picture>
  <br>
  <sub>Windows 2.6.0 · 连接概览。截图中的节点、延迟和流量均为演示数据。</sub>
</p>

## 下载安装

| 平台 | 下载 v2.6.0 | 如何选择 |
| --- | --- | --- |
| Windows x64 | [单文件 EXE](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink.exe) · [同版 ZIP](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-windows-x64-standalone.zip) | 直接运行 `MaoLink.exe`。建议使用 Windows 10 21H1 或更新版本。 |
| Windows x64 | [完整解压版](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-windows-x64.zip) | 功能与单文件版相同。完整解压后运行 `MaoLink/MaoLink.exe`。 |
| Android 9+ | [ARM64 APK](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-android-arm64-v8a.apk) | 适合大多数近年的 Android 手机。 |
| Android 9+ | [通用 APK](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-android-universal.apk) | 不确定架构时选这个版本，包含 ARM64、ARMv7 和 x86_64。 |

Windows 版本未签名，两个 APK 使用同一个开发签名。安装前可核对 [SHA-256 校验值](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/SHA256SUMS.txt)，版本说明见 [v2.6.0 发布页](https://github.com/hulovexu1314/MaoLink/releases/tag/v2.6.0)。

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

<p align="center">
  <img src="docs/screenshots/android-overview.png" width="29%" alt="Android 连接概览与 VPN 开关">
  <img src="docs/screenshots/android-nodes.png" width="29%" alt="Android 节点选择与批量测速">
  <img src="docs/screenshots/android-subscriptions.png" width="29%" alt="Android 订阅管理与本地文件导入">
  <br>
  <sub>Android 早期版本的演示截图 · 连接概览、节点选择、订阅管理。2.6.0 调整了底部导航和设置布局。</sub>
</p>

## 如何自动选线

- **订阅带有自动组。** 选择 `url-test` 组，内核会按订阅指定的间隔和延迟容差选线。手动固定节点后，可点「恢复自动选择」。
- **订阅只有手选组。** 开启「智能优选」后，MaoLink 每 5 分钟比较候选节点的延迟。当前节点可用且与最快节点相差不超过 30 毫秒时，继续使用当前节点。
- **只想排除部分节点。** 保存地区或名称关键词，自动选线会跳过匹配项，手选组仍可选用这些节点。

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/windows-nodes-zh-dark.png">
    <img src="docs/screenshots/windows-nodes-zh-light.png" width="820" alt="Windows 节点选择，展示智能优选、关键词过滤和 12 个示例节点的延迟">
  </picture>
</p>

## 配置与分流

- **订阅格式**支持 Clash / Mihomo YAML 与 JSON、兼容的 sing-box JSON、节点链接和 Base64 文本。单次导入上限为 12 MB。使用远程规则提供器或外部文件时，请先查看[格式限制与示例](docs/subscription-formats.md)。
- **自定义规则**可按域名、关键词或 IP 网段匹配流量，Windows 还支持按程序名匹配。规则模式下可选择代理、直连、拒绝或 SOCKS5 落地代理。严格保护期间使用全局代理，暂停分流。
- **本地端口**默认为 `127.0.0.1:10090`，HTTP 与 SOCKS5 共用。选择「仅本地端口」时，需要在目标应用中填写该地址。
- **代理内核**默认使用 Mihomo v1.19.35。断开连接后，可在「设置管理 → 应用 → 开发者选项」试用 Concord v0.1.1+3。

## 隐私与反馈

MaoLink 不保存登录密码。Windows 使用当前用户的 DPAPI 保护本机订阅和会话，Android 使用由 Keystore 管理的密钥。登录、同步和查询套餐时，服务商仍能看到请求来源 IP。

[提交问题](https://github.com/hulovexu1314/MaoLink/issues)时，请附上系统版本、MaoLink 版本、连接方式和复现步骤。**不要公开订阅地址、登录凭据或导出的配置**，Base64 文本也能还原出节点凭据。

## 从源码构建

Windows 和 Android 都依赖仓库外的 `../native-export/` 共享源码，单独克隆本仓库无法完成构建。只需使用客户端时，请直接下载[发行包](https://github.com/hulovexu1314/MaoLink/releases/latest)。

| 平台 | 技术栈 | 构建入口 |
| --- | --- | --- |
| Windows | C++20、Qt 6 Widgets、CMake | [构建与自检](docs/windows.md#windows-源码构建与自检) · [解压版](build-native.ps1) · [单文件版](build-standalone.ps1) |
| Android | 原生 Java 界面、JNI、C++ | [构建与签名](android/README.md#在-windows-上构建) · [构建脚本](build-android.ps1) |

## 许可证

本仓库中 MaoLink 的原创代码和文档采用 [MIT + NO CLAUDE 许可证（MITNC-1.0）](LICENSE)。第 2 条将 Anthropic 及条款中列明的其他主体排除在授权范围之外。

第三方组件沿用各自的许可证。再分发说明见 [Qt 和内核许可说明](native/licenses/Qt-NOTICE.txt)及[许可文件目录](native/licenses/)。
