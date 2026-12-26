package io.maolink.app;

import android.app.PendingIntent;
import android.app.StatusBarManager;
import android.content.ComponentName;
import android.content.Intent;
import android.graphics.drawable.Icon;
import android.net.VpnService;
import android.os.Build;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;

/** A passive tile. It observes the same service as the app while the shade is open. */
public final class MaoTile extends TileService {
    static void offer(Ui ui) {
        String manual="下拉打开系统快捷设置，点编辑，将 MaoLink 拖到已启用的磁贴。首次连接请在应用中完成 VPN 授权。";
        if (Build.VERSION.SDK_INT>=33) try {
            MainActivity activity=ui.a;
            StatusBarManager manager=activity.getSystemService(StatusBarManager.class);
            if (manager!=null) {
                manager.requestAddTileService(new ComponentName(activity,MaoTile.class),"MaoLink",
                        Icon.createWithResource(activity,R.drawable.ic_shieldcheck),activity.getMainExecutor(),result->{
                            if (result==StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_ADDED)
                                ui.app.toast("已添加 MaoLink 磁贴");
                            else if (result==StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_ALREADY_ADDED)
                                ui.app.toast("MaoLink 磁贴已在快捷设置中");
                            else if (result!=StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_NOT_ADDED &&
                                    !activity.isFinishing() && !activity.isDestroyed()) ui.info("快捷设置磁贴",manual);
                        });
                return;
            }
        } catch (RuntimeException ignored) { /* Use the system's edit panel on other launchers. */ }
        ui.info("快捷设置磁贴",manual);
    }
    private final Runnable update=this::refresh;
    private App app() { return (App)getApplication(); }
    @Override public void onStartListening() {
        super.onStartListening();
        app().refreshTile=update;
        refresh();
    }
    @Override public void onStopListening() {
        if (app().refreshTile==update) app().refreshTile=null;
        super.onStopListening();
    }
    @Override public void onDestroy() {
        if (app().refreshTile==update) app().refreshTile=null;
        super.onDestroy();
    }
    private void refresh() {
        Tile tile=getQsTile();
        if (tile==null) return;
        App app=app();
        int state=app.status;
        boolean online=state==App.ON, busy=state==App.STARTING || state==App.STOPPING;
        String text=!app.ready?(app.loadError.isEmpty()?"载入中":"打开应用检查"):
                busy?(state==App.STARTING?"正在连接":"正在断开"):
                online?(app.core!=null && !app.core.vpn?"本地端口":"VPN 已连接"):
                app.profile==null?"添加订阅":"未连接";
        tile.setLabel("MaoLink");
        tile.setContentDescription("MaoLink · "+text);
        if (Build.VERSION.SDK_INT>=29) tile.setSubtitle(text);
        tile.setState(busy || !app.ready && app.loadError.isEmpty()?Tile.STATE_UNAVAILABLE:
                online?Tile.STATE_ACTIVE:Tile.STATE_INACTIVE);
        tile.updateTile();
    }
    @Override public void onClick() {
        super.onClick();
        App app=app();
        int expected=app.status;
        long revision=app.statusRevision;
        Profile profile=app.profile;
        Runnable request=()->{
            if (ConnectionPolicy.sameTileRequest(expected,app.status,revision,app.statusRevision,profile,app.profile))
                toggle(expected);
        };
        if (isLocked()) unlockAndRun(request);
        else request.run();
    }
    private void toggle(int expected) {
        App app=app();
        if (app.status!=expected) return;
        try {
            if (expected==App.ON) { MaoVpn.stop(app); return; }
            if (expected!=App.OFF) return;
            if (!app.ready || app.profile==null ||
                    (ConnectionPolicy.vpn(app.state) && VpnService.prepare(this)!=null)) {
                app.toast("请在 MaoLink 中完成订阅、VPN 授权或系统锁定设置");
                openApp();
                return;
            }
            MaoVpn.connect(app);
            if (app.status==App.OFF) openApp();
        } catch (RuntimeException failure) { app.toast("请在 MaoLink 中连接"); }
    }
    @SuppressWarnings("deprecation")
    private void openApp() {
        Intent launch=new Intent(this,MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK|Intent.FLAG_ACTIVITY_CLEAR_TOP);
        if (Build.VERSION.SDK_INT>=34)
            startActivityAndCollapse(PendingIntent.getActivity(this,9,launch,PendingIntent.FLAG_IMMUTABLE));
        else startActivityAndCollapse(launch);
    }
}
