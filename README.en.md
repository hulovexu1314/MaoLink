<p align="center">
  <img src="native/assets/brand.png" width="88" height="88" alt="MaoLink cat logo">
</p>

<h1 align="center">MaoLink</h1>

<p align="center">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

<p align="center">
  <a href="#downloads">Download v2.7.0</a> ·
  <a href="CHANGELOG.en.md">Changelog</a> ·
  <a href="docs/features-2.7.0.md">Feature guide (Chinese)</a> ·
  <a href="#first-connection">Quick start</a> ·
  <a href="#automatic-server-selection">Server selection</a> ·
  <a href="#building-from-source">Build from source</a>
</p>

**MaoLink is a third-party proxy client for Windows and Android.** Import your own subscription without an account, or sign in to Maomaoyun to sync servers and check your remaining data. From the overview, you can switch servers, monitor latency and live transfer rates, and open network diagnostics.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/windows-overview-en-dark.png">
    <img src="docs/screenshots/windows-overview-en-light.png" width="820" alt="Windows overview showing the active server, latency, routing mode, connection type, and live transfer rates">
  </picture>
  <br>
  <sub>Connection overview in an earlier Windows build with sample servers, latency, and traffic data.</sub>
</p>

## Downloads

| Platform | Download v2.7.0 | Which build to choose |
| --- | --- | --- |
| Windows x64 | [Standalone EXE](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink.exe) · [Same EXE in a ZIP](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink-2.7.0-windows-x64-standalone.zip) | Run `MaoLink.exe` directly. Windows 10 21H1 or later is recommended. |
| Windows x64 | [Full ZIP](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink-2.7.0-windows-x64.zip) | Same features as the standalone build. Extract the entire archive and run `MaoLink/MaoLink.exe`. |
| Android 9+ | [ARM64 APK](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink-2.7.0-android-arm64-v8a.apk) | Recommended for most recent Android phones. |
| Android 9+ | [Universal APK](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/MaoLink-2.7.0-android-universal.apk) | Choose this if you are unsure of your device architecture. Includes ARM64, ARMv7, and x86_64. |

Check the [SHA-256 hashes](https://github.com/hulovexu1314/MaoLink/releases/download/v2.7.0/SHA256SUMS.txt) before installing. All files are on the [v2.7.0 release page](https://github.com/hulovexu1314/MaoLink/releases/tag/v2.7.0).

- **The Windows builds are unsigned.** Exit MaoLink from the system tray before upgrading and keep the filename `MaoLink.exe`. If you use service mode, check the service version in the [Windows guide](docs/windows.md) (Chinese).
- **Android updates require a matching signature and the same or a higher version code.** Both APKs use the same development signing key as the v2.6.0 release in this repository. Uninstalling the app or clearing its data deletes local subscriptions, settings, and backups.

## What’s new in 2.7.0

| Feature | How it works and what changed |
| --- | --- |
| 1. Server health | Right-click a server on Windows or long-press it on Android to see seven days of availability, median latency, and latency variation. Subscriptions with the same name keep separate histories. |
| 2. Smart selection 2.0 | Choose conservative, balanced, or responsive switching. MaoLink retries a timeout before switching and reassesses servers when the network changes. |
| 3. Service routing | In **Settings → Routing**, choose exits for AI, streaming, development, gaming, and messaging. New server selections are flagged if the protocol, address, or port changes, even when the name stays the same. |
| 4. Per-app VPN on Android | On Android 10+, include or exclude selected apps when strict protection and system VPN lockdown are off. An empty or invalid selection prevents the VPN from starting in either mode. |
| 5. Usage and expiry alerts | When an HTTPS subscription provides valid `Subscription-Userinfo` data, MaoLink alerts you at 90% usage or within seven days of expiry. Other valid fields remain visible if one is malformed. |
| 6. Rules from live connections | Inspect the matched rule and create a rule for a domain, IP address, or Windows process. If the session changes before confirmation, select the connection again. |
| 7. AI and streaming checks | Check the public pages of ChatGPT, Claude, Gemini, YouTube, Netflix, and Disney+ in Diagnostics. Results distinguish sign-in prompts, region restrictions, timeouts, and other responses. |
| 8. Android Quick Settings tile | Grant VPN access in the app first, then use the tile to connect or disconnect. A pending action is canceled if the subscription or connection changes while you unlock the device. |
| 9. Network diagnostics | Check your subscription, ports, and protection settings in one step. Once connected, you can also test internet connectivity. Changing networks clears old results. |
| 10. Merge subscriptions | Combine servers from 2 to 20 sources. MaoLink removes duplicates and numbers conflicting names. If a pinned server changes, merging again preserves the previous snapshot. |
| 11. Backups and history | Back up imported subscriptions manually or restore a previous configuration saved during an update. Restore as a separate copy, or restore global custom rules or service routing independently. |
| 12. Customizable Home | Use the controls in the upper right to show or hide usage, charts, plan details, and shortcuts. You can restore the default layout at any time. |

Service checks use your current routing and report how the public page responds at that moment. They cannot confirm account access, regional catalogs, or paid playback. See the [feature guide in Chinese](docs/features-2.7.0.md) and the [changelog](CHANGELOG.en.md).

## First connection

1. **Import a subscription.** Open **Subscriptions**. Sign in to Maomaoyun or choose **Link or paste** or **Local file** to import a subscription URL, server links, or a configuration file.
2. **Choose a server.** Open **Nodes**, select a group, and test latency across the group. Pick a server or use automatic selection. A **Core ready** indicator means you can run tests. You still need to connect from the overview.
3. **Connect from Home.** Follow the instructions for your platform below. Once connected, check the active server, latency, and transfer rates.

### Windows

Choose **System**, **TUN**, or **Local only**, then click **Connect**. On first use, select **User mode** to run without installing a service, or install the Windows service for **Service mode**. TUN requires a compatible driver and either service mode or administrator privileges.

To block direct traffic if the proxy stops, use service mode and keep direct fallback disabled. Strict protection affects the entire computer. Apps that bypass the proxy may lose network access. Connecting in user mode enables direct fallback.

### Android

Tap the connect button on the overview and approve the system VPN request. For the default strict protection on Android 10 or later, open the system VPN settings for MaoLink and enable **Always-on VPN** and **Block connections without VPN**. Android can continue blocking traffic after you exit the app.

On Android 9, enable direct fallback (允许直连回退) under **Settings → Network** before connecting. **On either platform, direct fallback can expose your public IP address if the proxy fails.**

Including or excluding selected apps requires both strict protection and Android’s VPN lockdown to be off. Apps outside the VPN may connect directly.

<p align="center">
  <img src="docs/screenshots/android-overview.png" width="29%" alt="Android VPN overview and live transfer rates">
  <img src="docs/screenshots/android-nodes.png" width="29%" alt="Android server selection and batch latency testing">
  <img src="docs/screenshots/android-subscriptions.png" width="29%" alt="Android subscription management and local file import">
  <br>
  <sub>Android overview, servers, and subscriptions in an earlier build.</sub>
</p>

## Automatic server selection

- **Your subscription has an automatic group.** Select the `url-test` group to use the provider’s test interval and latency tolerance. You can pin a server and resume automatic selection later.
- **Your subscription has only manual groups.** Smart selection weighs the current latency against seven days of local history every five minutes. Pick a conservative, balanced or responsive setting. MaoLink rechecks a timeout before switching.
- **You want to exclude certain servers.** Enter regions or names in **Exclude**. Automatic selection skips matching servers, but you can still pick them manually.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/windows-nodes-en-dark.png">
    <img src="docs/screenshots/windows-nodes-en-light.png" width="820" alt="Windows Nodes screen with Smart selection, keyword exclusions, and latency results for 12 sample servers">
  </picture>
</p>

## Configuration and routing

- **Subscriptions.** Import Clash or Mihomo YAML and JSON, compatible sing-box JSON, server links, or Base64 text. The input limit is 12 MB. Configurations that depend on remote providers or external files may need a self-contained version. See the [format examples in Chinese](docs/subscription-formats.md).
- **Rule mode** checks custom rules first, then service routing, then subscription rules. Match domains, keywords, IP ranges, or Windows process names to proxy, bypass, block, or use a SOCKS5 exit. Strict protection uses global proxy mode and suspends routing rules.
- **Service routing** matches common domains and lets you pick a server or group. If the target becomes invalid, MaoLink blocks requests that match that service rule. To enable protocol, address, and port checks for a server previously saved by name, select and save it again.
- **Local proxy.** HTTP and SOCKS5 share `127.0.0.1:10090` by default. In **Local only** mode, configure the target app to use that address.
- **Proxy core.** Mihomo v1.19.35 is the default. Disconnect before trying the experimental Concord v0.1.1+3 core under **Settings → App → Developer options**.

## Privacy and support

MaoLink does not store your login password. It protects local subscriptions and sessions with the current user’s DPAPI on Windows and keys managed by Android Keystore on Android. Your provider can see the source IP of sign-in, sync, and usage requests.

**Backups and merged snapshots may contain server credentials.** Existing copies remain after you delete the original subscription or sign out. Delete related snapshots, restored copies, and backups to remove them too. Local backups cannot be transferred between devices.

When [reporting a problem](https://github.com/hulovexu1314/MaoLink/issues), include your OS version, MaoLink version, connection type, and steps to reproduce it. **Keep subscription URLs, credentials, and exported profiles private.** Base64 text can also contain recoverable server credentials.

## Building from source

Both platforms require shared source files in `../native-export/` outside this repository. A fresh clone alone is insufficient. To run the client without building it, use the [release downloads](#downloads).

| Platform | Toolchain | Build scripts |
| --- | --- | --- |
| Windows | C++20, Qt 6 Widgets, CMake | [Full ZIP](build-native.ps1) · [Standalone](build-standalone.ps1) |
| Android | Native Java UI, JNI, C++ | [Android build](build-android.ps1) |

The detailed [Windows guide](docs/windows.md) and [Android guide](android/README.md) are in Chinese. The app translates navigation and common controls into English. Some settings and hints remain in Chinese.

## License

MaoLink’s original code and documentation in this repository are covered by the [MIT + No Capture License (MITNC-1.1)](LICENSE). If Section 2 does not exclude you, this source-available license allows commercial use, modification, and redistribution under its terms. When redistributing, retain the copyright notice, full license text, SPDX identifier `LicenseRef-MITNC-1.1`, and any attribution or rights-management identifiers required by Section 1.

The published [MaoLink 2.7.0 release](https://github.com/hulovexu1314/MaoLink/blob/v2.7.0/LICENSE) remains under the license shipped with it.

Third-party components retain their own licenses. See the [Qt and proxy core notices](native/licenses/Qt-NOTICE.txt) and [third-party licenses](native/licenses/) for redistribution details.
