package io.maolink.app;

import android.Manifest;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.*;
import android.net.*;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.util.*;
import org.json.*;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Util.*;
import static io.maolink.app.Palette.*;

public final class MainActivity extends Activity implements App.Observer {
    static final int HOME=0, NODES=1, SUBS=2, LOGS=3, SETTINGS=4;
    private static final String[] HEADERS = {"连接概览","节点选择","订阅管理","运行日志","设置管理"};
    private static final String[] NAV = {"概览","节点","订阅管理","运行日志","设置管理"};
    private static final String[] SYMBOLS = {"LayoutDashboard","Network","Cloud","ScrollText","Settings"};
    private static final int ASK_VPN=51, ASK_NOTIFICATIONS=52, OPEN=53, SAVE=54;
    private static final String[][] LABELS = {
        {"概览","Home","概覽","홈","ホーム","Trang chủ","خانه"},
        {"节点","Nodes","節點","노드","ノード","Máy chủ","گره‌ها"},
        {"订阅管理","Profiles","訂閱管理","구독 관리","購読管理","Cấu hình","اشتراک‌ها"},
        {"运行日志","Logs","執行記錄","로그","ログ","Nhật ký","گزارش‌ها"},
        {"设置管理","Settings","設定管理","설정 관리","設定管理","Cài đặt","تنظیمات"},
        {"外观","Look","外觀","테마","外観","Giao diện","ظاهر"},
        {"启动","Startup","啟動","시작","起動","Khởi động","شروع"},
        {"预测性返回手势动画","Predictive back animation","預測性返回手勢動畫","예측 뒤로 가기 애니메이션","予測型「戻る」アニメーション","Hiệu ứng xem trước khi quay lại","پویانمایی بازگشت پیش‌بینانه"},
        {"从屏幕边缘滑动，预览上一页","Swipe from either edge to preview the previous page","從螢幕邊緣滑動，預覽上一頁","화면 가장자리에서 밀어 이전 화면 미리보기","画面の端からスワイプして前の画面をプレビュー","Vuốt từ cạnh màn hình để xem trước trang trước","برای پیش‌نمایش صفحهٔ قبل از لبهٔ صفحه بکشید"},
        {"网络","Network","網路","네트워크","ネットワーク","Mạng","شبکه"},
        {"分流","Routing","分流","라우팅","ルート","Định tuyến","مسیریابی"},
        {"常规","General","一般","일반","一般","Chung","عمومی"},
        {"代理","Proxy","代理","프록시","プロキシ","Proxy","پراکسی"},
        {"工具","Tools","工具","도구","ツール","Công cụ","ابزار"},
        {"开发者选项","Developer options","開發人員選項","개발자 옵션","開発者向けオプション","Tùy chọn nhà phát triển","گزینه‌های توسعه‌دهنده"},
        {"应用","App","應用","앱","アプリ","Ứng dụng","برنامه"},
        {"跟随系统","System","跟隨系統","시스템","システム","Hệ thống","سیستم"},
        {"定时","Timed","排程","시간","時間","Hẹn giờ","زمانی"},
        {"未连接","Offline","未連線","연결 안 됨","未接続","Ngoại tuyến","قطع"},
        {"已连接","Online","已連線","연결됨","接続中","Trực tuyến","متصل"}
    };
    final Map<String,Integer> iconCache = new HashMap<>();
    final int[] offsets = new int[NAV.length];
    App app;
    Palette palette;
    Flags flags;
    JSONObject dictionary=obj();
    int tab=-1, language, settingsGroup, nodeSort, flowFilter, days=0, rank=0, level, sitesFilter;
    String detail="", expanded="", query="", flows="", servicePage="notice";
    Ui screen;
    FrameLayout currentPage;
    private BackNavigation backNavigation;
    private byte[] export;
    private boolean started, notificationAsked, exiting;
    private String pendingSwitch="";
    private String replacementId="";
    private Uri pickedFile;
    final Diagnostics.Checks checks = new Diagnostics.Checks();
    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        app = (App)getApplication();
        if (saved!=null) {
            tab = saved.getInt("tab",-1); detail=saved.getString("detail","");
            expanded=saved.getString("expanded","");
            replacementId=saved.getString("replacementId","");
            pickedFile=saved.getParcelable("pickedFile");
            settingsGroup=saved.getInt("group");
            int[] y=saved.getIntArray("offsets");
            if (saved.containsKey("mainPage")) {
                tab=Arrays.asList(HEADERS).indexOf(saved.getString("mainPage"));
                if (y!=null && y.length==offsets.length) System.arraycopy(y,0,offsets,0,offsets.length);
            } else {
                // Restore the old live connection tab as a settings detail.
                if (tab==2) { tab=SETTINGS; detail="实时连接"; }
                else if (tab==3) tab=SUBS;
                else if (detail.equals("运行日志")) { tab=LOGS; detail=""; }
                settingsGroup=0;
            }
            if (tab==SETTINGS && !detail.equals("实时连接") && !Diagnostics.handles(detail)) detail="";
        }
        try { dictionary = json(asset(this,"translations.json")); } catch (Exception ignored) {}
        flags = new Flags(this);
        Window w = getWindow();
        if (Build.VERSION.SDK_INT>=30) w.setDecorFitsSystemWindows(false);
        w.setStatusBarColor(Color.TRANSPARENT); w.setNavigationBarColor(Color.TRANSPARENT);
        if (Build.VERSION.SDK_INT>=29) { w.setStatusBarContrastEnforced(false); w.setNavigationBarContrastEnforced(false); }
        if (Build.VERSION.SDK_INT>=33) backNavigation=new BackNavigation(this);
    }
    @Override protected void onStart() {
        super.onStart(); app.observer=this; started=true;
        if (screen==null || app.ready && tab<0 || !app.loadError.isEmpty()) changed();
        else if (palette.dark!=night(this,app.state) || screen.state!=app.state ||
                screen.status!=app.status || screen.revision!=app.statusRevision) changed();
        else { screen.tick(); }
        deliverFile();
    }
    @Override protected void onResume() {
        super.onResume();
        // System VPN settings may have changed without restarting the tunnel.
        if (screen instanceof Options) ((Options)screen).refreshVpnStatus();
    }
    @Override protected void onStop() {
        started=false;
        if (screen instanceof Checkup) screen.leave();
        if (backNavigation!=null) backNavigation.reset();
        if (app.observer==this) app.observer=null;
        super.onStop();
    }
    @Override protected void onDestroy() {
        if (backNavigation!=null) backNavigation.close();
        if (screen!=null) screen.leave();
        if (export!=null) Arrays.fill(export,(byte)0);
        super.onDestroy();
    }
    @Override public void onConfigurationChanged(Configuration config) {
        super.onConfigurationChanged(config);
        if (backNavigation!=null) backNavigation.reset();
        if (screen!=null && palette.dark!=night(this,app.state)) changed();
    }
    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        remember();
        if (tab>=0 && tab<HEADERS.length) out.putString("mainPage",HEADERS[tab]);
        out.putString("detail",detail); out.putString("expanded",expanded);
        out.putInt("group",settingsGroup); out.putIntArray("offsets",offsets);
        out.putString("replacementId",replacementId); out.putParcelable("pickedFile",pickedFile);
    }
    int icon(String name) {
        Integer old=iconCache.get(name); if (old!=null) return old;
        int res=getResources().getIdentifier(name.equals("brand")?"brand":"ic_"+name.toLowerCase(Locale.ROOT),"drawable",getPackageName());
        iconCache.put(name,res); return res;
    }
    String t(String key) {
        if (language==0) return key;
        for (String[] row : LABELS) if (row[0].equals(key)) return row[language];
        return array(dictionary,key).optString(language-1,key);
    }
    void remember() {
        if (screen!=null && tab>=0 && detail.isEmpty()) offsets[tab]=screen.offset();
    }
    void tab(int target) {
        remember();
        if (target==tab && detail.isEmpty()) {
            offsets[target]=0;
            if (target==SETTINGS) settingsGroup=0;
        }
        tab=target; detail=""; draw(offsets[tab]);
    }
    void networkSettings() {
        offsets[SETTINGS]=0;
        settingsGroup=0;
        tab(SETTINGS);
    }
    void open(String page) {
        remember(); detail=page; draw(0);
    }
    void showAccount(JSONObject item) {
        expanded=item.optString("id");
        offsets[SUBS]=0;
        tab(SUBS);
    }
    int backTarget() {
        if (!detail.isEmpty()) return tab;
        int start=app.profile==null?SUBS:HOME;
        return tab<0 || tab==start ? -1 : start;
    }
    boolean confirmDisconnect() {
        return app.state.optString("close","background").equals("disconnect") && app.status!=App.OFF;
    }
    void back() {
        int target=backTarget();
        if (target>=0) { tab(target); return; }
        if (confirmDisconnect()) { exit(); return; }
        moveTaskToBack(true);
    }
    @Override public void onBackPressed() { back(); }
    void exit() {
        Runnable quit=() -> {
            pendingSwitch="";
            app.tests.stop();
            if (app.status!=App.OFF) { exiting=true; MaoVpn.stop(app); }
            else finishExit();
        };
        if (app.status==App.OFF) quit.run();
        else screen.confirm("退出程序","退出会断开当前连接。","断开并退出",quit);
    }
    private void finishExit() {
        app.opened=false;
        finishAndRemoveTask();
    }
    void chooseSubscription(String id) {
        if (app.status!=App.OFF) {
            screen.confirm("切换订阅","切换前会断开当前连接。","断开并切换",()->{ pendingSwitch=id; MaoVpn.stop(app); });
        } else app.subs.select(id,()->{ expanded=id; tab(HOME); });
    }
    @Override public void changed() {
        if (isFinishing() || isDestroyed()) return;
        if (app.status==App.OFF && exiting) { finishExit(); return; }
        if (app.status==App.OFF && !pendingSwitch.isEmpty()) {
            String id=pendingSwitch; pendingSwitch=""; chooseSubscription(id); return;
        }
        if (!app.ready) {
            TextView notice=new TextView(this);
            notice.setGravity(Gravity.CENTER); notice.setPadding(48,48,48,48);
            notice.setText(app.loadError.isEmpty() ? "MaoLink" : app.loadError);
            if (!app.loadError.isEmpty()) notice.setOnClickListener(v -> { app.load(); changed(); });
            setContentView(notice); return;
        }
        if (tab<0 || tab>=NAV.length) {
            tab=app.profile==null?SUBS:HOME;
            if (tab==SUBS && !app.state.has("active")) {
                JSONObject saved=Subscriptions.accountWithoutProfile(app.state);
                if (saved!=null) expanded=saved.optString("id");
            }
        }
        if (!app.opened && started) {
            app.opened=true;
            if (app.profile!=null && app.state.optBoolean("autoConnect") && app.status==App.OFF)
                app.ui(this::connect);
        }
        // Unrelated events such as a latency refresh must not tear down a live check.
        if (screen instanceof Checkup && Checkup.TITLE.equals(detail) && ((Checkup)screen).sameContext()
                && palette.dark==night(this,app.state)) return;
        int y=detail.isEmpty()?offsets[tab]:0;
        draw(screen==null?y:screen.offset());
    }
    @Override public void tick() {
        if (screen==null || !started) return;
        if (palette.dark!=night(this,app.state)) changed();
        else screen.tick();
    }
    Ui create(int target,String page) {
        if (!page.isEmpty()) {
            if (page.equals(Checkup.TITLE)) return new Checkup(this);
            if (page.equals("实时连接")) return new Connections(this);
            if (Diagnostics.handles(page)) return new Diagnostics(this,page);
            if (page.equals("我的设备") || page.equals("服务中心")) return new Services(this);
        }
        switch (target) {
            case NODES: return new Nodes(this);
            case SUBS: return new Sources(this);
            case LOGS: return new Diagnostics(this,"运行日志");
            case SETTINGS: return new Options(this);
            default: return new Overview(this);
        }
    }
    void draw(int y) {
        if (isDestroyed() || isFinishing() || !app.ready) return;
        if (backNavigation!=null) backNavigation.reset();
        if (screen!=null) screen.leave();
        palette=new Palette(this,app.state);
        language=Math.min(LABELS[0].length-1,Math.max(0,app.state.optInt("language")));
        Ui u=screen=create(tab,detail);
        int bars=Build.VERSION.SDK_INT<30 ?
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE|View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN|View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION : 0;
        if (!palette.dark) bars |= View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR|View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
        getWindow().getDecorView().setSystemUiVisibility(bars);
        currentPage=renderPage(u,tab,detail);
        setContentView(currentPage);
        currentPage.requestApplyInsets();
        u.restore(y);
        pageReady();
    }
    void commitBack(int target,Ui next,FrameLayout page) {
        remember();
        tab=target; detail="";
        screen.leave();
        screen=next;
        currentPage=page;
        pageReady();
    }
    private void pageReady() {
        if (backNavigation!=null) backNavigation.update();
        screen.tick();
        deliverFile();
    }
    FrameLayout renderPage(Ui u,int target,String page) {
        FrameLayout bg=palette.background(this);
        bg.setOnApplyWindowInsetsListener((v,ins)->{
            if (Build.VERSION.SDK_INT>=30) {
                Insets i=ins.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout()|WindowInsets.Type.ime());
                v.setPadding(i.left,i.top,i.right,i.bottom);
            } else v.setPadding(ins.getSystemWindowInsetLeft(),ins.getSystemWindowInsetTop(),
                    ins.getSystemWindowInsetRight(),ins.getSystemWindowInsetBottom());
            return ins;
        });
        LinearLayout stack=u.column();
        FrameLayout.LayoutParams container = new FrameLayout.LayoutParams(MATCH_PARENT,MATCH_PARENT,Gravity.CENTER_HORIZONTAL);
        bg.addView(stack,container);
        bg.addOnLayoutChangeListener((v,l,top,r,b,ol,ot,or,ob)->{
            int width=Math.min(u.dp(730),r-l-v.getPaddingLeft()-v.getPaddingRight());
            if (width>0 && width!=container.width) { container.width=width; stack.setLayoutParams(container); }
        });
        LinearLayout bar=u.row();
        u.add(stack,bar,MATCH_PARENT,60,0,page.isEmpty()?17:6,1,16,0);
        if (page.isEmpty()) u.add(bar,u.icon("brand",31,0),31,31);
        else u.add(bar,u.action("ArrowLeft","返回",this::back),44,44);
        u.space(bar,page.isEmpty()?10:3);
        TextView title=u.one(t(page.isEmpty()?HEADERS[target]:page),21,palette.ink,true);
        title.setAccessibilityHeading(true);
        u.fill(bar,title);
        if (page.isEmpty()) {
            if (u instanceof Overview)
                u.add(bar,u.action("SlidersHorizontal","自定义概览",((Overview)u)::customize),44,44,0,0,0,5,0);
            int status=u.status;
            Core core=app.core;
            String statusText=new String[]{"未连接","连接中","已连接","正在断开"}[status];
            if (status==App.ON && core!=null && !core.vpn) statusText="本地端口";
            TextView chip=u.pill("●  "+t(statusText),status==App.ON?palette.good:status==App.OFF?palette.muted:palette.accent);
            u.add(bar,chip,WRAP_CONTENT,WRAP_CONTENT);
        }
        u.add(stack,u.frame,MATCH_PARENT,0,1,0,0,0,0);
        u.build();
        if (page.isEmpty()) navigation(u,stack,target);
        return bg;
    }
    private void navigation(Ui u,LinearLayout stack,int selected) {
        LinearLayout nav=u.row(); nav.setBackgroundColor(palette.dark?0xeb21263b:0xeefbfcff);
        u.pad(nav,8,6);
        for (int i=0;i<NAV.length;i++) {
            final int target=i;
            boolean on=selected==i;
            int color=on?palette.accent:palette.muted;
            LinearLayout cell=u.column(); cell.setGravity(Gravity.CENTER);
            if (on) cell.setBackground(u.bg(palette.soft,14));
            u.add(cell,u.icon(SYMBOLS[i],21,color),22,22);
            u.add(cell,u.center(t(NAV[i]),12,color,on),MATCH_PARENT,18,0,1,3,1,0);
            u.add(nav,cell,0,55,1,1,0,1,0);
            cell.setSelected(on); cell.setContentDescription(t(HEADERS[i]));
            u.click(cell,()->tab(target));
        }
        u.put(stack,nav,0);
    }
    void connect() {
        if (!started || app.status!=App.OFF) return;
        if (app.profile==null) { tab(SUBS); return; }
        if (Build.VERSION.SDK_INT>=33 && !notificationAsked &&
                checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED) {
            notificationAsked=true;
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},ASK_NOTIFICATIONS);
            return;
        }
        try {
            if (ConnectionPolicy.vpn(app.state)) {
                Intent prompt=VpnService.prepare(this);
                if (prompt!=null) { startActivityForResult(prompt,ASK_VPN); return; }
            }
            MaoVpn.connect(app);
        } catch (Exception e) { app.toast("此设备未提供可用的 VPN 服务"); }
    }
    @Override public void onRequestPermissionsResult(int request,String[] permissions,int[] results) {
        super.onRequestPermissionsResult(request,permissions,results);
        if (request==ASK_NOTIFICATIONS) app.ui(this::connect);
    }
    void copyText(String value) {
        getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("MaoLink",value));
        if (Build.VERSION.SDK_INT<33) app.toast("已复制");
    }
    void openDocument() { openDocument(""); }
    void openDocument(String id) {
        replacementId=id;
        Intent intent=new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try { startActivityForResult(intent,OPEN); } catch (ActivityNotFoundException e) { app.toast("未找到可用的文件选择器"); }
    }
    private void deliverFile() {
        if (pickedFile==null || !started || !(screen instanceof Sources)) return;
        Uri uri=pickedFile;
        String replace=replacementId;
        pickedFile=null; replacementId="";
        ((Sources)screen).file(uri,replace);
    }
    void saveDocument(String file,byte[] data) {
        if (isFinishing() || isDestroyed()) { Arrays.fill(data,(byte)0); return; }
        export=data;
        try {
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                    .setType("application/octet-stream").putExtra(Intent.EXTRA_TITLE,file),SAVE);
        } catch (ActivityNotFoundException e) { Arrays.fill(export,(byte)0); export=null; app.toast("未找到可用的文件选择器"); }
    }
    @Override protected void onActivityResult(int request,int code,Intent data) {
        super.onActivityResult(request,code,data);
        if (request==ASK_VPN) {
            if (code==RESULT_OK) MaoVpn.connect(app); else app.toast("VPN 未获授权，保持断开");
            return;
        }
        Uri uri=data==null?null:data.getData();
        boolean valid=code==RESULT_OK && uri!=null && "content".equals(uri.getScheme());
        if (request==OPEN && valid) {
            pickedFile=uri;
            deliverFile();
        }
        if (request==SAVE) {
            byte[] bytes=export; export=null;
            if (bytes==null) { if (valid) app.toast("导出已中断，请重新导出"); return; }
            if (!valid) { Arrays.fill(bytes,(byte)0); return; }
            app.network.execute(()->{
                try (OutputStream out=getContentResolver().openOutputStream(uri,"wt")) {
                    if (out==null) throw new IOException();
                    out.write(bytes); out.flush(); app.toast("已导出文件");
                } catch (Exception ex) { app.toast("无法写入所选文件"); }
                finally { Arrays.fill(bytes,(byte)0); }
            });
        }
    }
}
