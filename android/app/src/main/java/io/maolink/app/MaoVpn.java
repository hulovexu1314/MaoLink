package io.maolink.app;

import android.app.*;
import android.content.*;
import android.net.VpnService;
import android.os.Build;
import android.os.ParcelFileDescriptor;
import java.io.IOException;
import java.util.Set;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import static io.maolink.app.Profile.active;

public final class MaoVpn extends VpnService {
    private static final String START="io.maolink.app.CONNECT", STOP="io.maolink.app.DISCONNECT";
    private static final String CHANNEL="maolink.tunnel";
    private static final int ID=101;
    private final AtomicBoolean cancelled = new AtomicBoolean();
    private App app;
    private Core running;
    private ParcelFileDescriptor device;
    private boolean tunnel, destroyed;
    private int retries;

    static void connect(App app) {
        if (!app.ready || app.profile == null || app.status != App.OFF) return;
        try {
            app.status = App.STARTING;
            app.startForegroundService(new Intent(app,MaoVpn.class).setAction(START));
            app.changed();
        } catch (RuntimeException error) {
            app.status = App.OFF;
            app.toast("无法开启前台服务，请回到应用后重试");
            app.changed();
        }
    }
    static void stop(App app) {
        MaoVpn service = app.owner;
        if (service != null) service.requestStop();
        else if (app.status == App.STARTING)
            app.startService(new Intent(app,MaoVpn.class).setAction(STOP));
    }
    @Override public void onCreate() {
        super.onCreate();
        app = (App)getApplication();
        app.owner = this;
        NotificationChannel channel = new NotificationChannel(CHANNEL,"连接状态",NotificationManager.IMPORTANCE_LOW);
        channel.setShowBadge(false); channel.setSound(null,null);
        getSystemService(NotificationManager.class).createNotificationChannel(channel);
    }
    private Notification notification(String summary) {
        int flags = PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT;
        PendingIntent show = PendingIntent.getActivity(this,0,new Intent(this,MainActivity.class),flags);
        PendingIntent stop = PendingIntent.getService(this,1,new Intent(this,MaoVpn.class).setAction(STOP),flags);
        return new Notification.Builder(this,CHANNEL).setSmallIcon(R.drawable.ic_shieldcheck)
                .setContentTitle("MaoLink").setContentText(summary).setContentIntent(show)
                .setOngoing(true).setOnlyAlertOnce(true).setCategory(Notification.CATEGORY_SERVICE)
                .setVisibility(Notification.VISIBILITY_PUBLIC)
                .addAction(new Notification.Action.Builder(null,"断开",stop).build()).build();
    }
    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent == null ? "" : intent.getAction();
        if (STOP.equals(action)) { requestStop(); return START_NOT_STICKY; }
        if (cancelled.get() || app.status == App.ON) return START_NOT_STICKY;
        startForeground(ID,notification("正在连接…"));
        boolean always = SERVICE_INTERFACE.equals(action) || (Build.VERSION.SDK_INT >= 29 && isAlwaysOn());
        app.status = App.STARTING;
        app.changed();
        app.worker.execute(() -> {
            if (cancelled.get() || running != null) return;
            if (intent == null && !always && !app.state.optBoolean("recover",true)) { requestStop(); return; }
            tunnel = always || ConnectionPolicy.vpn(app.state);
            startTunnel();
        });
        return START_STICKY;
    }
    boolean systemProtected() {
        return Build.VERSION.SDK_INT>=29 && ConnectionPolicy.systemReady(Build.VERSION.SDK_INT,isAlwaysOn(),isLockdownEnabled());
    }
    // Both switches are mutable independently of MaoLink. A VPN that was
    // valid at establishment may no longer meet the requested scope.
    boolean verifyProtection() {
        if (cancelled.get()) return false;
        boolean strict=ConnectionPolicy.strict(app.state);
        if (!tunnel || (!strict && "all".equals(app.state.optString("applicationMode","all")))) return true;
        String problem;
        try {
            problem=ConnectionPolicy.protectionError(app.state,Build.VERSION.SDK_INT,
                    Build.VERSION.SDK_INT>=29 && isAlwaysOn(), Build.VERSION.SDK_INT>=29 && isLockdownEnabled());
        } catch (RuntimeException unavailable) {
            problem="无法确认系统 VPN 锁定状态，已停止连接";
        }
        if (problem.isEmpty()) return true;
        app.needsVpnLock=strict;
        app.log(3,"系统 VPN 锁定与连接设置不符，已停止连接");
        app.toast(problem);
        requestStop();
        return false;
    }
    private void applyApplications(Builder builder,Set<String> packages) throws Exception {
        // Android forbids mixing allow and deny lists. An explicit allow list
        // already excludes our own socket-owning UID.
        boolean include="include".equals(ConnectionPolicy.applicationMode(app.state));
        if (!include) builder.addDisallowedApplication(getPackageName());
        if (!packages.isEmpty() && !AppRouting.launchable(getPackageManager(),getApplicationInfo().uid)
                .keySet().containsAll(packages))
            throw new IllegalArgumentException("已选应用已卸载、停用或不可见，请更新按应用代理列表");
        for (String name:packages) {
            try {
                int uid=getPackageManager().getApplicationInfo(name,0).uid;
                if (uid==getApplicationInfo().uid)
                    throw new IllegalArgumentException("不能选择与 MaoLink 共用身份的应用");
                if (include) builder.addAllowedApplication(name);
                else builder.addDisallowedApplication(name);
            } catch (android.content.pm.PackageManager.NameNotFoundException unavailable) {
                throw new IllegalArgumentException("按应用代理列表含已卸载或不可见的应用，请更新选择");
            }
        }
    }
    private void startTunnel() {
        if (cancelled.get()) return;
        try {
            Profile profile = app.profile;
            if (!app.ready || profile == null) throw new IllegalArgumentException("请先导入可用订阅");
            boolean strict = ConnectionPolicy.strict(app.state);
            if (strict && (Build.VERSION.SDK_INT<29 || !tunnel)) {
                app.needsVpnLock = true;
                throw new IllegalArgumentException("严格保护需要 Android 10 或更高版本和系统 VPN");
            }
            if (tunnel && prepare(this) != null) throw new IllegalArgumentException("请在应用内允许 VPN 连接");
            Set<String> packages=ConnectionPolicy.applications(app.state,getPackageName(),Build.VERSION.SDK_INT,tunnel,false);
            running = new Core(this,profile,app.state,active(app.state),tunnel,false);
            if (tunnel) {
                Builder builder = new Builder().setSession("MaoLink").setMtu(1500)
                        .addAddress("172.19.0.1",30).addRoute("0.0.0.0",0)
                        .addDnsServer("172.19.0.2")
                        .setBlocking(false).setConfigureIntent(notification("").contentIntent);
                applyApplications(builder,packages);
                if (strict || app.state.optBoolean("ipv6"))
                    builder.addAddress("fdfe:dcba:9876::1",126).addRoute("::",0);
                if (Build.VERSION.SDK_INT>=29) builder.setMetered(false);
                device = builder.establish();
                if (device == null) throw new IllegalArgumentException("系统未建立 VPN，请重新授权");
            }
            // Android checks the owner of the active VPN when reporting lockdown.
            // Until establish() returns there may be no owner. Keep the engine
            // stopped until the OS confirms both protections for our own VPN.
            if (!verifyProtection()) return;
            running.start(device == null ? -1 : device.getFd(),cancelled);
            if (!verifyProtection()) return;
            app.started(running);
            if (strict) app.log(1,"系统无 VPN 连接阻止已启用 · 全局代理");
            app.ui(() -> {
                if (!cancelled.get() && !destroyed)
                    startForeground(ID,notification(tunnel ? (packages.isEmpty()?"VPN 已连接":"VPN 已连接 · "+AppRouting.summary(app.state))
                            : "仅本地端口 · "+Util.endpoint(app.state.optInt("port",10090))));
            });
        } catch (Exception | LinkageError error) {
            if (!cancelled.get()) {
                app.log(3,"连接失败");
                app.toast(Util.message(error));
                requestStop();
            }
        }
    }
    private void release() {
        app.tests.stop();
        app.core = null;
        if (running != null) { running.close(); running = null; }
        if (device != null) {
            try { device.close(); } catch (IOException ignored) {}
            device = null;
        }
    }
    void failed() {
        if (cancelled.get()) return;
        if (app.state.optBoolean("recover",true) && retries < 2) {
            app.log(2,"内核意外停止，准备重新连接");
            app.status = App.STARTING;
            app.changed();
            release();
            app.traffic.end();
            app.worker.schedule(this::startTunnel,++retries*2,TimeUnit.SECONDS);
        } else {
            app.toast("内核意外停止，连接已关闭");
            requestStop();
        }
    }
    private void requestStop() {
        if (!cancelled.compareAndSet(false,true)) return;
        app.status = App.STOPPING;
        app.changed();
        app.worker.execute(() -> {
            release();
            app.finishTraffic();
            app.ui(() -> {
                if (!destroyed) {
                    stopForeground(STOP_FOREGROUND_REMOVE);
                    stopSelf();
                }
                if (app.owner == this) { app.owner = null; app.stopped(); }
            });
        });
    }
    @Override public void onRevoke() { requestStop(); }
    @Override public void onDestroy() {
        destroyed = true;
        requestStop();
        super.onDestroy();
    }
}
