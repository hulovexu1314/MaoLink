<p align="center">
  <img src="native/assets/brand.png" width="88" height="88" alt="MaoLink cat logo">
</p>

<h1 align="center">MaoLink</h1>

<p align="center">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

<p align="center">
  <a href="https://github.com/hulovexu1314/MaoLink/releases/latest">Download the latest release</a> ·
  <a href="#first-connection">Quick start</a> ·
  <a href="#automatic-server-selection">Server selection</a> ·
  <a href="#building-from-source">Build from source</a>
</p>

**MaoLink is a third-party proxy client for Windows and Android.** Sign in to Maomaoyun to sync servers and check your remaining data, or import your own subscription without an account. The overview shows your active server, latency, and live transfer rates. You can switch servers right from that screen.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/windows-overview-en-dark.png">
    <img src="docs/screenshots/windows-overview-en-light.png" width="820" alt="Windows overview showing the active server, latency, routing mode, connection type, and live transfer rates">
  </picture>
  <br>
  <sub>Windows 2.6.0 · Connection overview with sample servers, latency, and traffic data.</sub>
</p>

## Downloads

| Platform | Download v2.6.0 | Which build to choose |
| --- | --- | --- |
| Windows x64 | [Standalone EXE](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink.exe) · [Same EXE in a ZIP](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-windows-x64-standalone.zip) | Run `MaoLink.exe` directly. Windows 10 21H1 or later is recommended. |
| Windows x64 | [Full ZIP](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-windows-x64.zip) | Same features as the standalone build. Extract the entire archive and run `MaoLink/MaoLink.exe`. |
| Android 9+ | [ARM64 APK](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-android-arm64-v8a.apk) | Recommended for most recent Android phones. |
| Android 9+ | [Universal APK](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/MaoLink-2.6.0-android-universal.apk) | Choose this if you are unsure of your device architecture. Includes ARM64, ARMv7, and x86_64. |

The Windows builds are unsigned. Both APKs use the same development signing key. Check the [SHA-256 hashes](https://github.com/hulovexu1314/MaoLink/releases/download/v2.6.0/SHA256SUMS.txt) before installing and see the [v2.6.0 release notes](https://github.com/hulovexu1314/MaoLink/releases/tag/v2.6.0) for details.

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

<p align="center">
  <img src="docs/screenshots/android-overview.png" width="29%" alt="Android VPN overview and live transfer rates">
  <img src="docs/screenshots/android-nodes.png" width="29%" alt="Android server selection and batch latency testing">
  <img src="docs/screenshots/android-subscriptions.png" width="29%" alt="Android subscription management and local file import">
  <br>
  <sub>Android overview, servers, and subscriptions in an earlier build. Version 2.6.0 changed the navigation bar and settings layout.</sub>
</p>

## Automatic server selection

- **Your subscription has an automatic group.** Select the `url-test` group to use the provider’s test interval and latency tolerance. You can pin a server and resume automatic selection later.
- **Your subscription has only manual groups.** Enable **Smart selection** to compare servers every five minutes. MaoLink keeps the current server if it is reachable and within 30 ms of the fastest candidate.
- **You want to exclude certain servers.** Enter regions or names in **Exclude**. Automatic selection skips matching servers, but you can still pick them manually.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/windows-nodes-en-dark.png">
    <img src="docs/screenshots/windows-nodes-en-light.png" width="820" alt="Windows Nodes screen with Smart selection, keyword exclusions, and latency results for 12 sample servers">
  </picture>
</p>

## Configuration and routing

- **Subscriptions.** Import Clash or Mihomo YAML and JSON, compatible sing-box JSON, server links, or Base64 text. The input limit is 12 MB. Configurations that depend on remote providers or external files may need a self-contained version. See the [format examples in Chinese](docs/subscription-formats.md).
- **Routing rules.** Match domains, keywords, or IP ranges. Windows also supports process names. In rule mode, send traffic through the proxy, connect directly, block it, or use an additional SOCKS5 exit. Strict protection uses global proxy mode and suspends custom routing.
- **Local proxy.** HTTP and SOCKS5 share `127.0.0.1:10090` by default. In **Local only** mode, configure the target app to use that address.
- **Proxy core.** Mihomo v1.19.35 is the default. Disconnect before trying the experimental Concord v0.1.1+3 core under **Settings → App → Developer options**.

## Privacy and support

MaoLink does not store your login password. It protects local subscriptions and sessions with the current user’s DPAPI on Windows and keys managed by Android Keystore on Android. Your provider can see the source IP of sign-in, sync, and usage requests.

When [reporting a problem](https://github.com/hulovexu1314/MaoLink/issues), include your OS version, MaoLink version, connection type, and steps to reproduce it. **Keep subscription URLs, credentials, and exported profiles private.** Base64 text can also contain recoverable server credentials.

## Building from source

Both platforms require shared source files in `../native-export/` outside this repository. A fresh clone alone is insufficient. To run the client without building it, use the [release downloads](https://github.com/hulovexu1314/MaoLink/releases/latest).

| Platform | Toolchain | Build scripts |
| --- | --- | --- |
| Windows | C++20, Qt 6 Widgets, CMake | [Full ZIP](build-native.ps1) · [Standalone](build-standalone.ps1) |
| Android | Native Java UI, JNI, C++ | [Android build](build-android.ps1) |

The detailed [Windows guide](docs/windows.md) and [Android guide](android/README.md) are in Chinese. The app translates navigation and common controls into English. Some settings and hints remain in Chinese.

## License

MaoLink’s original code and documentation in this repository are licensed under the [MIT + NO CLAUDE License (MITNC-1.0)](LICENSE). Section 2 excludes Anthropic and the other parties defined there from the license grant.

Third-party components retain their own licenses. See the [Qt and proxy core notices](native/licenses/Qt-NOTICE.txt) and [third-party licenses](native/licenses/) for redistribution details.
