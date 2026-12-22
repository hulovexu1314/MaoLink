# MaoLink 2.6.0 · Windows 与 Android

**MaoLink** 是一款适用于 Windows 和 Android 的第三方代理客户端，默认使用 Mihomo 内核。你可以登录猫猫云同步节点、查看套餐用量，也可以通过订阅链接或本地文件导入自己的配置。两端都支持自定义分流和实时流量监控。即使订阅只提供手选节点，也能开启「智能优选」，让 MaoLink 定期比较节点延迟，自动选线。

**MaoLink** is a third-party proxy client for Windows and Android that uses Mihomo by default. Sign in to Maomaoyun to sync your servers and check your data usage, or import your own configuration from a subscription URL or local file. Both platforms support custom routing rules and real-time traffic monitoring. If your subscription only offers manual server selection, you can enable Smart selection to let MaoLink periodically compare latency and switch servers for you.

手机端安装包、VPN 设置与构建步骤见 [Android 版](android/README.md)。下文介绍 Windows x64 版。桌面版是未签名的第三方客户端，使用 C++20 和 Qt 6 Widgets，建议使用 Windows 10 21H1 或更新的 64 位系统。

## 下载与升级

[下载 MaoLink v2.6.0 · Windows / Android](https://github.com/hulovexu1314/MaoLink/releases/tag/v2.6.0) · [SHA-256 校验文件](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/SHA256SUMS.txt)

Windows 默认使用 **Mihomo**，内置 v1.19.35。开发者选项提供实验性的 [Concord v0.1.1+3](https://github.com/concord-net/concord/releases/tag/v0.1.1%2B3)。单文件版和解压版功能相同。旧版保存的 sing-box 内核选择会被忽略，下次保存网络设置时清除。仍可导入和导出兼容的 sing-box JSON。

| 构建产物 | 使用方法 |
| --- | --- |
| [Windows x64 单文件版](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink.exe) | 直接运行 `MaoLink.exe`，也可下载[单文件压缩包](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-windows-x64-standalone.zip)后解压运行。 |
| [Windows x64 解压版](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-windows-x64.zip) | 动态 Qt 版，完整解压后运行 `MaoLink/MaoLink.exe`。 |

升级前先在托盘选择「退出 MaoLink」。保留 `MaoLink.exe` 文件名，以便开机自启和服务识别程序。新版沿用当前 Windows 用户的订阅和设置。单文件版会在 `%LOCALAPPDATA%\MaoLink\bundles\<程序 SHA-256>` 释放内核、地理库、服务助手和许可证，启动时校验并修复这些文件。

**使用过服务模式的用户**请在「设置管理 → 网络」检查服务状态。服务与安装时的客户端文件绑定。若提示版本不匹配，先卸载旧服务，再安装并启动当前版本。卸载会解除网络保护。

## 首次连接

1. 在「订阅管理」展开「猫猫云」并选择「登录导入」，也可直接导入链接、文本或本地文件。导入后可能启动本地内核用于预热和测速，此时不会自动接管系统代理或 TUN。
2. 在「节点选择」选组和节点，按需保存排除关键词。
3. 在「连接概览」选择「系统代理」「TUN 模式」或「仅本地端口」，点「点击连接」。首次连接在原页选择运行模式。取消会保留原设置。
4. 选「用户模式连接」可免安装使用。此操作会开启「允许直连回退」，代理异常时可能暴露本机公网 IP。需要系统断网保护时，选「安装服务并连接」，按提示授权安装。应用会记住选择，之后可在「设置管理 → 网络」修改。使用 TUN 需要可用驱动和服务模式或管理员权限。使用系统代理时，程序会备份原设置，断开时尝试恢复并保留其他软件在此期间所做的更改。
5. 连接后，概览显示当前实际节点、延迟、时长和本次收发流量。概览可见时约每 30 秒复测一次 HTTPS 延迟，节点变化后重新测量，直连模式暂停。

## 订阅管理与用量

**猫猫云套餐**在折叠状态下也会显示套餐名、用量、剩余量、进度、到期时间、下次重置、用量更新时间和最近成功获取节点的时间。服务商只返回重置天数时，日期标为「预计」。缺少时间的字段显示「—」。

- 登录和同步配置时会更新套餐。猫猫云是当前订阅且「订阅管理」页可见时，距上次更新满 **5 分钟**会尝试单独查询用量。可在连接中点「刷新用量」。这项查询不会下载节点、改写节点更新时间或重启内核。切换到其他订阅后，猫猫云卡片显示上次数据。
- 手动订阅支持 HTTPS 地址、节点链接、Base64 文本和 UTF-8 文件，单次输入上限 12 MB。可直接按 Ctrl+V，或选「链接或粘贴」「本地文件」。下载前请核对来源域名。已连接时新增订阅只保存到列表，点「切换」并确认断开后才会使用新订阅。
- HTTPS 订阅的自动更新默认关闭，可选每 1、6、12、24 或 72 小时。程序运行时才检查，当前订阅需等内核停止且回到概览再更新。更新失败保留上次有效配置。文件订阅更新会重新读取原文件，删除条目会保留原文件。

### 导入与导出

支持 Clash / Mihomo YAML 和 JSON、兼容的 sing-box 出站、手选组及基础路由。支持基础 AnyTLS、Hysteria2、Shadowsocks、Trojan、VMess、VLESS、TUIC v5、HTTP 和 SOCKS5。依赖外部文件或远程规则提供器的配置可能无法直接使用。详见[格式限制和示例](docs/subscription-formats.md)，动态版解压后请看同目录的 `subscription-formats.md`。

展开当前订阅，在「配置诊断」核对可用和跳过的节点数。服务端只提供预览或缺少参数时，相关记录不能用于连接或导出。「导出配置」提供 Mihomo YAML，并在可完整转换时提供 sing-box JSON、节点链接 TXT 或 Base64 订阅 TXT。请选择新文件名，程序不会覆盖已有文件。

导出的是节点快照，配置文件使用端口 10090 和独立手选组，省略原始复杂路由、账号会话及账号专用 DNS。依赖专用 DNS 的节点在其他客户端可能无法连接。**导出文件及订阅地址可能包含凭据，请勿分享。Base64 可直接还原。**

## 节点选择与过滤

| 当前订阅 | 选线方式 |
| --- | --- |
| 有 `url-test` 自动组 | 优先使用「订阅自动选择」，隐藏智能优选。当前内核按订阅提供的间隔和容差测速，缺省为 300 秒和 50 毫秒。手动点选可固定节点，点「恢复自动选择」解除。 |
| 没有 `url-test` 自动组 | 手选组可开启「智能优选」。客户端每 5 分钟比较当前组直接列出的候选节点，当前节点比最快节点慢 30 毫秒以内时保持不变。手选节点或换组后关闭优选。 |

优先使用订阅自动组可保留提供方的切换节奏，避免重复测速。智能优选为只提供手选节点的订阅补充自动选线。

- 在「节点选择」填入「排除关键词」并保存。两种方式共用一份清单，自动回退组和负载均衡组也会过滤。手选组仍可使用这些节点。关键词可用逗号、分号或顿号分隔，忽略大小写和全半角。「香港」也匹配 HK、HKG、Hong Kong 和香港旗帜。
- 改动自动组成员需要重新加载内核。连接中会先请求确认，应用后需手动重连。若自动组因此没有可用节点，请调整关键词。
- 「全部测速」通过节点访问 `https://www.gstatic.com/generate_204`，显示 HTTPS 请求耗时。右键节点可对比 HTTP 和 HTTPS 延迟。可在「设置管理 → 代理」调整测速方式及并发数。

## 设置管理

六个分区在同一页平铺。点击顶部标签可跳转，也可以上下滚动。左侧「运行日志」常驻，实时连接从「网络」打开。

| 分区 | 常用设置 |
| --- | --- |
| 网络 | 实时连接、用户模式与服务模式、允许直连回退、解除网络保护、IPv6、DNS 覆写 |
| 代理 | 本地代理入口、终端代理、节点测速、批量测速并发、落地代理 |
| 分流 | 自定义规则、启停、排序和保存 |
| 常规 | 主题、语言、开机自启、自动连接、异常退出后重连、关闭方式、轻量模式 |
| 工具 | 本机流量统计、网站测试与 IP |
| 应用 | 开发者选项、版本、[作者主页](https://space.bilibili.com/247027649)、开源许可、本机数据、退出程序 |

### 服务模式与直连回退

「用户模式」以当前用户权限运行所选内核，无需安装或启动服务。「服务模式」由 Windows 服务 `MaoLinkCore` 运行随包的内置版本，桌面窗口可保持普通权限。安装位置为 `%ProgramFiles%\MaoLink Service`。服务随 Windows 启动待命，只为安装用户的匹配客户端提供服务。

切换运行模式前请先断开连接。若仅有预热内核，确认停止后即可切换，使用本地端口的应用会短暂断开。切回用户模式会保留已安装的服务，可展开「管理已安装的服务」停止或卸载。用户模式下看不到安装按钮，点击「服务模式」会按实际状态提示安装、启动或直接选择。安装、启动、停止和卸载服务时会请求管理员权限，请等待操作完成并查看状态。

| 允许直连回退 | 连接行为 |
| --- | --- |
| 关闭（默认） | 严格保护要求服务模式，用户模式仍可预热和测速。连接期间固定为全局代理，排除代理组中的直连候选，暂停分流。服务在本地配置和端口检查通过后、启动内核前应用 Windows 网络过滤规则。 |
| 开启 | 确认后可用用户模式或服务模式连接，恢复已保存的规则、全局或直连模式。系统断网保护停用，应用自行联网、分流或代理异常时可能暴露本地公网 IP。 |

**严格保护会影响整台电脑。** Windows 过滤规则限制 IPv4 和 IPv6 直连，允许回环、DHCP、服务内核和已验证的 MaoLink TUN 接口。使用系统代理或仅本地端口时，未走代理的程序可能无法联网。预热及测速本身不会开启这层保护。

重启内核、切换连接方式或内核意外退出时，已有保护会保留。可尝试重新连接。若需要恢复直连，主动断开，或在未连接时进入「设置管理 → 网络」点「解除网络保护」。正常退出也会尝试解除。若提示状态无法核对，请先恢复匹配版本的服务再重试。切回用户模式或开启直连回退前，请先解除现有保护。

IPv6 和 DNS 覆写只影响内核。常规 DNS 和节点域名 DNS 支持 IP、`system`、HTTPS 与 TLS，每栏最多 8 个地址。节点 DNS 留空时沿用账号专用解析或常规 DNS。断开后点「保存 DNS 与 IPv6」应用。

### 本地入口、终端和落地代理

- **本地代理入口**供本机程序接入 MaoLink。HTTP 和 SOCKS5 默认共用 `127.0.0.1:10090`，断开后可修改端口。
- **终端代理**控制概览中本地地址和复制按钮的显示，并可为新开的 PowerShell、CMD 或 Git Bash 设置 HTTP 和 HTTPS 代理。开关不改变内核端口监听或系统环境变量。关闭后，已有终端可执行「复制清除命令」提供的命令。
- **落地代理**指定流量离开入口节点后经过的 SOCKS5 出口，可保存 20 个，选一个启用。流量路径为「本机应用 → MaoLink → 入口节点 → 落地代理 → 目标网站」。自定义规则中的「代理」只经入口，「落地代理」会再经所选出口。
- **自定义规则**在规则模式下从上到下匹配，先于订阅规则。最多保存 200 条，可按域名、域名后缀、关键词、IP 网段或程序名匹配，选择代理、直连、拒绝或落地代理。严格保护下已保存的规则会保留，恢复规则模式后生效。

### 启动、托盘与工具

- 开机自启默认关闭。启用后登录 Windows 时静默启动到托盘。「自启时自动连接」可单独关闭，TUN 需要预先确认。「异常退出后重连」默认关闭，控制手动打开应用时是否尝试恢复异常中断的连接。自动连接结果见「运行日志」。
- 关闭窗口默认隐藏到托盘并保留连接。自动轻量模式开启后，隐藏 30 秒且没有待保存编辑时释放页面，内核和统计继续运行。要完全退出，请在托盘选择「退出 MaoLink」。
- 「实时连接」显示当前连接、节点、规则和流量，可筛选或关闭连接。「本机流量统计」保留最近 30 天经过本机内核的流量，含域名和进程名，支持清空。服务商计费以账号套餐用量为准。
- 「网站测试与 IP」可对比直连与经内核的 HTTPS 请求。直连会跳过系统代理，仍可能由 TUN 接管或受严格保护阻断。公网 IP 默认手动查询，所选服务能看到查询出口 IP。

### 运行日志与开发者选项

「运行日志」保留本次运行最近 250 条应用事件，可筛选和清空。「设置管理 → 应用 → 开发者选项」默认关闭。开启后可调整日志级别、导出诊断日志、维护用户模式内核，并显示托盘中的目录和重启操作。诊断导出只含版本、状态、计数和事件类别，省略原始消息、账号、订阅地址、节点及访问记录。

打开「设置管理 → 应用 → 开发者选项」，在「代理内核」中选择 Mihomo 或 Concord。请先断开连接。若内核仅在预热，切换前会询问是否停止预热。已导入订阅时，切到 Concord 前会先用它校验当前配置。校验失败时保留原选择，切换成功后下次连接生效。排除关键词和订阅共用同一份本机设置。关闭开发者选项会恢复 Mihomo。服务模式同样支持两套随包内核，与代理内核的选择相互独立。

Concord 随 MaoLink 升级。Mihomo 的在线内核更新仅适用于**用户模式**。点「检查更新」可从 [Mihomo 官方稳定版](https://github.com/MetaCubeX/mihomo/releases/latest) 获取 Windows x64 compatible 包，经摘要校验和配置自检后保存到 `%LOCALAPPDATA%\MaoLink\CoreUpdates`。自动更新默认关闭，开启后约每 24 小时检查一次。下次启动用户模式内核时生效。更新版启动失败会尝试内置版本，「恢复内置」也可手动回退并关闭自动更新。服务模式始终运行随客户端提供的版本。

## 数据与隐私

- Windows 本机数据位于 `%LOCALAPPDATA%\MaoLink`。订阅、会话和账号缓存保存在 `profile.dpapi`，网络设置保存在 `network-options.dpapi`，本机流量统计保存在 `traffic.dpapi`，均受当前 Windows 用户的 DPAPI 保护。程序不保存登录密码。退出账号会移除账号会话、节点和缓存，保留独立订阅及已导出的文件。
- Windows 上 Mihomo 从私有管道读取运行配置。Concord 的命令行接口读取临时文件，文件仅供文件所有者及系统访问，使用关闭即删除标志。完成校验或确认内核监听后立即关闭文件。不要把导出的配置发给他人。
- 两端均不向猫猫云发送定时设备心跳或离线通知，请求头不附带设备标识、机型和系统版本。仍可主动打开「我的设备」查询服务端列表、历史或确认移除设备。登录、同步和套餐查询需要访问账号接口，服务商仍能看到请求来源 IP。接口对照见 [API 差异记录](docs/api-diff-5.6.3.json)。

## Windows 源码构建与自检

在 MaoLink 仓库根目录运行 PowerShell。准备 Visual Studio 2026 桌面 C++ 工具链、支持对应生成器的 CMake，以及仓库外的共享源代码和本地依赖。构建脚本会核对内核和打包资源摘要。

```text
../native-export/                                      共享转换源码、third_party 和 licenses.txt
compat-upstream/mihomo-windows-amd64-compatible-v1.19.35.exe
compat-upstream/geo/Country.mmdb
compat-upstream/geo/geosite.dat
```

两个 Windows 构建脚本都会调用 [Concord 下载脚本](scripts/get-concord.ps1)，自动准备并核对固定版本 Windows x64 核心文件的 SHA-256。动态版脚本在缺少 SDK 时下载并校验 Qt 6.8.3。单文件版首次构建还需 Ninja 和 Python，脚本会下载、校验并编译静态 Qt。两个脚本各自构建并运行离线自检，动态版输出到 `dist/2.6.0/`，单文件版输出到 `dist/2.6.0-standalone/`。

```powershell
# 动态 Qt 版
powershell.exe -NoProfile -File .\build-native.ps1 -Pack

# 单文件版
powershell.exe -NoProfile -File .\build-standalone.ps1 -Pack
```

在发行版 EXE 所在目录可单独运行自检。退出码 0 表示通过本地检查。自检不会登录真实账号、安装系统服务或接管 Windows 代理，也不能替代实际联网和服务切换测试。

```powershell
$p = Start-Process -FilePath .\MaoLink.exe -ArgumentList '--self-test' -WindowStyle Hidden -Wait -PassThru
$p.ExitCode
```

Windows 的 `native/core_backend.hpp` 和 Android 的 `CoreBackend.java` 负责选择随包内核。Windows 服务只接受内置的两种选择，并独立验证程序摘要。仓库不包含内核二进制、地理库、SDK、签名密钥或发行包。

## 第三方许可

在「设置管理 → 应用 → 开源许可」查看本机随包许可。Qt 6.8.3 使用 LGPL v3，Mihomo 使用 GPL v3，Concord 使用 GPL v3 或更高版本。发行包还包含 Qt 第三方组件、nlohmann/json、yaml-cpp、Lucide、Feather 和 flag-icons 的声明。静态版可在干净构建目录中通过 `build-standalone.ps1 -QtPrefix <兼容静态 Qt SDK 路径>` 重新链接。再分发时请一并提供相应源码和构建材料，详见 [Qt 和内核许可说明](native/licenses/Qt-NOTICE.txt)。
