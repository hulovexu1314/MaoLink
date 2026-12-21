//! MaoLink's isolated Android process for the pinned Concord engine.
//! The Java VPN service remains the sole owner of Android network settings.
#![allow(
    unsafe_code,
    reason = "adopting the JNI launcher's private descriptors"
)]

use std::fs::File;
use std::io::{Read, Write};
use std::os::fd::{FromRawFd, OwnedFd};
use std::sync::Arc;
use std::time::Duration;

use concord::platform::{AndroidPlatform, PlatformHost};
use concord_api::{Control, ControlOptions, ControlService, EventBus, Origin, Reload};
use concord_engine::{Engine, EngineConfig, HostProfile};
use concord_proto::types::{
    ConfigPatchParams, CoreInitParams, Empty, TunSource, TunStartParams, TunnelMode,
};
use serde_json::Value;
use tokio_util::sync::CancellationToken;

// MaoVpn excludes this package before establishing the VPN. The engine is an
// exec child with that same UID. No per-socket Java callback is required.
struct ExcludedApp;
impl PlatformHost for ExcludedApp {
    fn protect(&self, _: i32) -> bool {
        true
    }
    fn resolve_uid(&self, _: i32, _: &str, _: &str) -> i32 {
        -1
    }
    fn resolve_package(&self, _: i32) -> String {
        String::new()
    }
}

type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;

async fn run() -> Result<()> {
    let mut args = std::env::args().skip(1);
    let home = args.next().ok_or("missing home")?;
    let check = match args.next().as_deref() {
        Some("validate") => true,
        Some("run") => false,
        _ => return Err("missing command".into()),
    };
    // SAFETY: process.cpp installs one end of the private socketpair on fd 0.
    let mut channel = unsafe { File::from_raw_fd(0) };
    let mut size = [0; 4];
    channel.read_exact(&mut size)?;
    let length = u32::from_le_bytes(size) as usize;
    if !(1..=24 * 1024 * 1024).contains(&length) {
        return Err("invalid profile length".into());
    }
    let mut bytes = vec![0; length];
    channel.read_exact(&mut bytes)?;
    let mut profile: Value = serde_json::from_slice(&bytes)?;
    bytes.fill(0);
    let vpn = profile["tun"]["enable"].as_bool().unwrap_or(false);
    let ipv6 = profile["ipv6"].as_bool().unwrap_or(false);
    let fields = profile.as_object_mut().ok_or("invalid profile")?;
    // The platform owns the VPN, so do not also open a named desktop TUN.
    fields.remove("tun");
    let strict = fields
        .remove("maolink-strict")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let sdk = fields
        .remove("maolink-sdk")
        .and_then(|v| v.as_i64())
        .and_then(|v| i32::try_from(v).ok())
        .ok_or("missing SDK level")?;
    let text = serde_json::to_string(&profile)?;
    drop(profile);
    // SAFETY: the launcher passes fd 3 only on a VPN run, never on validation.
    let tunnel = if vpn && !check {
        Some(unsafe { OwnedFd::from_raw_fd(3) })
    } else {
        None
    };
    let platform = Arc::new(AndroidPlatform::<ExcludedApp>::new());
    platform.set_host(Some(Arc::new(ExcludedApp)));
    platform.bind_sdk_version(move || sdk);
    let bus = EventBus::new();
    let engine = Engine::new(EngineConfig {
        sink: bus.clone(),
        host: HostProfile::android(),
        platform,
    });
    let control = Control::new(
        engine,
        bus,
        ControlOptions {
            privileged: false,
            capabilities: vec![],
            build: concord_engine::VERSION.to_owned(),
            profile_controller: true,
        },
    );
    control
        .core_init(CoreInitParams {
            home,
            sdk_int: Some(sdk),
        })
        .await?;
    let applied = control
        .reload_profile_as(Origin::Host, Reload::Text(text))
        .await?;
    if applied
        .warnings
        .iter()
        .any(|w| w.code.as_deref() == Some("proxy_quarantined") || w.level == "error")
    {
        return Err("unsupported nodes".into());
    }
    if check {
        control.shutdown().await;
        return Ok(());
    }
    if let Some(fd) = tunnel {
        let mut address = vec!["172.19.0.1/30".to_owned()];
        if ipv6 || strict {
            address.push("fdfe:dcba:9876::1/126".to_owned());
        }
        let handle = control.adopted_fds().adopt(fd);
        control
            .tun_start(TunStartParams {
                source: TunSource::Inherited { handle },
                mtu: Some(1500),
                address,
                dns: vec!["172.19.0.2".to_owned()],
                congestion_controller: None,
            })
            .await?;
    } else {
        control.engine_start(Empty {}).await?;
    }
    let stop = CancellationToken::new();
    let controller = tokio::spawn(concord_controller::serve(control.clone(), stop.clone()));
    // Only signal readiness after the engine has accepted the inherited VPN.
    channel.write_all(&[if vpn { 0xa1 } else { 0xa0 }])?;
    let mut message = [0; 1];
    while channel.read_exact(&mut message).is_ok() {
        let mode = match message[0] {
            0 => TunnelMode::Rule,
            1 => TunnelMode::Global,
            2 => TunnelMode::Direct,
            _ => break,
        };
        let accepted = (!strict || mode == TunnelMode::Global)
            && control
                .config_patch(ConfigPatchParams {
                    mode: Some(mode),
                    ..Default::default()
                })
                .await
                .is_ok();
        channel.write_all(&[if accepted { message[0] } else { 0xff }])?;
    }
    stop.cancel();
    let _ = tokio::time::timeout(Duration::from_secs(1), controller).await;
    control.shutdown().await;
    Ok(())
}

#[tokio::main(flavor = "multi_thread", worker_threads = 2)]
async fn main() -> std::process::ExitCode {
    // Never print a subscription, secret or error containing profile text.
    match run().await {
        Ok(()) => std::process::ExitCode::SUCCESS,
        Err(_) => std::process::ExitCode::FAILURE,
    }
}
