# MaoLink changelog

[简体中文](CHANGELOG.md) · English

## Unreleased

- MaoLink’s original code and documentation now use the [MIT + No Capture License (MITNC-1.1)](LICENSE). Licenses for existing releases and third-party components remain unchanged.

## [2.7.0 stable release](https://github.com/hulovexu1314/MaoLink/releases/tag/v2.7.0)

You can now choose a server based on a week of performance data, route different services through different servers, and recover earlier configurations after a subscription update. The release covers Windows and Android, with per-app VPN controls and a Quick Settings tile on Android.

### 12 new features

1. **Server health history.** Review seven days of availability, median latency, variation, spikes, and trends. Sort by stability, then right-click a server on Windows or long-press it on Android for details.
2. **Smart selection 2.0.** Eligible manual groups offer three sensitivity levels. Every five minutes, MaoLink weighs current latency against past stability. It retries timeouts and reassesses after network changes. Picking a server or changing groups manually turns smart selection off.
3. **Visual service routing.** Choose a server, group, or routing policy for AI assistants, streaming, developer tools, gaming, and social or messaging apps. You can inspect the domains in each category. In rule mode, custom rules take precedence over service routes, followed by subscription rules.
4. **Per-app VPN on Android.** On Android 10 or later, with strict protection off, route all apps through the VPN, include only selected apps, or exclude selected apps. Search by app or package name. Apps outside the VPN may connect directly.
5. **Plan details for HTTPS subscriptions.** After a successful update, the overview and subscription cards show usage and expiration details supplied in the provider’s `Subscription-Userinfo` header. Warnings appear at 90% usage or within seven days of expiration.
6. **Create rules from live connections.** Open a connection to add a rule for an exact domain, a domain and its subdomains, or a single IP address. Windows also supports process names. Confirmed rules go to the top of the custom list.
7. **AI and streaming service checks.** Check the public websites of ChatGPT, Claude, Gemini, YouTube, Netflix, and Disney+ individually or together over the current route. Results distinguish sign-in prompts, region notices, verification challenges, and connection failures. These checks cannot confirm account access or paid playback.
8. **Android Quick Settings tile.** Connect or disconnect the VPN from Quick Settings after granting VPN permission in the app. On Android 13 or later, you can request the tile from MaoLink. On earlier versions, add it manually.
9. **One-click network diagnostics.** While disconnected, check local configuration, ports, and protection settings. When connected and ready, MaoLink also checks Google and Cloudflare connectivity through the active core.
10. **Merge subscriptions.** Copy just the servers from 2 to 20 sources into an independent snapshot, leaving the originals intact. Exact duplicates are removed and conflicting names are numbered. If all sources are regular subscriptions, you can merge their local copies again after updating them.
11. **Backups and version history.** Keep up to 10 encrypted manual backups of regular subscriptions on this device. When configurations change, MaoLink retains the latest three previous versions per source, up to 12 in total. Restore a separate copy or recover global custom rules and service routes independently. Windows also supports restoring exclusion keywords separately.
12. **Customizable overview.** Use the control in the upper-right corner to show or hide routing, usage, charts, plan details, and shortcuts. Restore the default layout at any time. Connection status and controls stay visible.

### Key fixes

- Health history now distinguishes subscriptions and server endpoints, so identically named servers keep separate records. A whole batch timing out no longer counts against every server. Losing or changing networks clears stale diagnostic results.
- New service routes to specific servers check the name, protocol, host, and port. If a server keeps its name but changes address, affected requests are blocked until you confirm the destination again. Stale rule dialogs and delayed tile actions can no longer change a newer connection.
- A malformed plan field no longer hides other valid values. Failed updates preserve the previous configuration and usage. Merging again distinguishes the default first server from a manual selection and keeps the original snapshot if a source disappears, a pinned server changes, or validation fails.
- Windows now orders versions correctly during rapid saves and records history only after the configuration is saved successfully. On Android, you can start diagnostics immediately after canceling a service check.
- Android rechecks timeouts after reconnecting so a failure from an earlier session cannot trigger a switch. When local history fills up, MaoLink keeps representative samples from each day and the latest measurement.
- Android rechecks the selected apps at connection time. If you turn off system VPN lockdown while strict protection is active, MaoLink stops the connection and prompts you to review the settings. On Windows, hiding usage now also clears the speed chart option.

### Compatibility improvements

This release includes the improvements prepared for 2.6.1, which was never released separately.

- **Windows** uses shorter executable names for the service and cores. MaoLink checks both TCP and UDP ports before starting Mihomo and verifies SHA-256 before migrating an older user-mode core. If migration fails, it uses the bundled version.
- **Android** preserves subscription files if the index cannot be read. Under strict protection, default selections skip direct connections and groups without a proxy route. If a group or routing change fails, MaoLink attempts to restore the previous state and disconnects if it cannot verify recovery. Traffic tracking also avoids double-counting after a pause.

### Upgrading

- **Windows** users should exit MaoLink from the system tray first and keep the name `MaoLink.exe`. If you use service mode, check the service status. If the versions do not match, uninstall the old service, then install and start the new one. Network protection is disabled while the service is uninstalled.
- **Android** requires the same signing certificate and a version code at least as high as the installed one for an in-place update. Uninstalling or clearing app data removes local subscriptions, settings, and encrypted backups. Per-app VPN controls are incompatible with strict protection and Android VPN lockdown.
- **Existing service routes** to specific servers still match by name. Reselect and save the server to enable endpoint checks. Disconnect before restoring global rules or service routes, as these changes affect all subscriptions.
- **Backups are for recovery on this device only.** They exclude sign-in sessions, subscription update URLs, and exit proxy credentials. Backups, merged snapshots, and restored copies can contain server credentials. Removing a subscription or signing out leaves those copies intact. Delete them separately to remove the credentials.
