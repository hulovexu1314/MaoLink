#pragma once
#include <QString>
#include <QStringView>

namespace ui {
inline QString helpText(const QString& title, int language) {
    struct Topic {
        QStringView title;
        const char* text[7];
    };
    // Keep the language order in sync with preferences.cpp (cn, en, hk, kr, jp, vn, fa).
    static constexpr Topic topics[] = {
        {u"路由模式", {
            "规则模式按匹配条件选择代理、直连或拒绝。\n全局模式让进入 MaoLink 的流量都走所选代理组。\n直连模式跳过代理节点，直接访问目标。",
            "Rule mode sends requests through a proxy, connects directly or blocks them based on matching rules.\nGlobal sends all traffic handled by MaoLink through the selected group.\nDirect skips proxy nodes.",
            "規則會依目標決定使用代理、直連或拒絕。\n全域讓進入 MaoLink 的流量都走所選代理群組。\n直連會略過代理節點，直接連到目標。",
            "규칙 모드는 규칙에 따라 프록시, 직접 연결 또는 차단을 선택합니다.\n전체 모드는 MaoLink가 처리하는 모든 트래픽을 선택한 그룹으로 보냅니다.\n직접 모드는 프록시 노드를 거치지 않습니다.",
            "ルールでは条件に応じてプロキシ経由、直接接続、拒否を選びます。\nグローバルでは MaoLink が扱うすべての通信が選択中のグループを経由します。\n直接ではプロキシを経由しません。",
            "Quy tắc quyết định dùng proxy, kết nối trực tiếp hay chặn yêu cầu.\nToàn bộ chuyển mọi lưu lượng qua MaoLink đến nhóm đã chọn.\nTrực tiếp bỏ qua các máy chủ proxy.",
            "در حالت قانون، بسته به قوانین درخواست از پروکسی می‌گذرد، مستقیم وصل می‌شود یا مسدود می‌شود.\nدر حالت سراسری، تمام ترافیک ورودی به MaoLink از گروه انتخابی می‌گذرد.\nدر حالت مستقیم از پروکسی استفاده نمی‌شود."
        }},
        {u"连接方式", {
            "系统代理适合浏览器等遵循系统设置的应用。\nTUN 通过虚拟网卡转发流量，适合忽略系统代理的应用。请选择服务模式或以管理员权限运行。\n仅本地端口需在应用内手动填写代理地址。",
            "System works for browsers and other apps that use Windows proxy settings.\nTUN uses a virtual network adapter. Use service mode or run as administrator.\nLocal only lets you set the HTTP or SOCKS5 proxy address manually in individual apps.",
            "系統代理適用於遵循 Windows 代理設定的瀏覽器等應用程式。\nTUN 透過虛擬網路介面卡接管流量，適合忽略系統代理的遊戲等程式，需要系統管理員權限。\n僅本機連接埠適合個別設定，請在程式中手動填入 HTTP 或 SOCKS5 代理位址。",
            "시스템은 Windows 프록시 설정을 따르는 브라우저 등에 적합합니다.\nTUN은 가상 네트워크 어댑터로 시스템 프록시를 무시하는 게임 등의 트래픽을 처리하며 관리자 권한이 필요합니다.\n로컬 전용은 원하는 앱에 HTTP 또는 SOCKS5 프록시 주소를 직접 입력할 때 사용합니다.",
            "システムは Windows のプロキシ設定に従うブラウザーなどに適しています。\nTUN は仮想ネットワークアダプターを使うため、システム設定を無視するゲームなどにも使えます。管理者権限が必要です。\nローカルでは対象アプリに HTTP または SOCKS5 のプロキシアドレスを手動で設定します。",
            "Hệ thống phù hợp với trình duyệt và ứng dụng dùng cài đặt proxy của Windows.\nTUN dùng card mạng ảo cho trò chơi và ứng dụng bỏ qua proxy hệ thống, cần quyền quản trị viên.\nCục bộ cho phép bạn nhập thủ công địa chỉ proxy HTTP hoặc SOCKS5 vào từng ứng dụng.",
            "حالت سیستم مناسب مرورگرها و برنامه‌هایی است که از تنظیمات پروکسی ویندوز پیروی می‌کنند.\nحالت TUN برای بازی‌ها و برنامه‌هایی که پروکسی سیستم را نادیده می‌گیرند از کارت شبکهٔ مجازی استفاده می‌کند و به دسترسی مدیر نیاز دارد.\nدر حالت محلی، نشانی پروکسی HTTP یا SOCKS5 را در هر برنامهٔ دلخواه وارد کنید."
        }},
        {u"IPv6", {
            "允许内核在解析域名时使用 IPv6 地址。网络没有可用的 IPv6 路由时，可关闭后重新连接。此设置不会修改系统网卡。",
            "Allow the core to resolve IPv6 addresses. If your network lacks IPv6 connectivity, disable this and reconnect. Windows adapter settings stay unchanged.",
            "允許核心解析 IPv6 位址。網路不支援時可關閉後重新連線。系統網卡設定不變。",
            "코어가 IPv6 주소를 조회하도록 허용합니다. IPv6 연결이 없으면 끄고 다시 연결하세요. Windows 어댑터 설정은 유지됩니다.",
            "コアによる IPv6 名前解決を許可します。IPv6 接続がない場合はオフにして再接続してください。Windows のアダプター設定は変わりません。",
            "Cho phép lõi phân giải địa chỉ IPv6. Nếu mạng không hỗ trợ, hãy tắt rồi kết nối lại. Thiết lập bộ điều hợp Windows vẫn giữ nguyên.",
            "به هسته اجازه می‌دهد نشانی‌های IPv6 را پیدا کند. اگر شبکه از IPv6 پشتیبانی نمی‌کند، آن را خاموش کنید و دوباره متصل شوید. تنظیمات ویندوز تغییر نمی‌کند."
        }},
        {u"DNS 覆写", {
            "常规 DNS 用于解析目标域名。节点 DNS 专门解析代理服务器地址，留空时沿用账号指定的解析设置。请使用可信的 DNS 服务，它可看到查询的域名。",
            "General DNS resolves destinations. Node DNS resolves proxy hosts. Leave it blank to keep provider settings. Choose a resolver you trust, as it can see the queried domains.",
            "一般 DNS 解析目標網域。節點 DNS 解析代理伺服器，留空沿用帳號設定。請選擇可信任的 DNS，解析服務可看到查詢的網域。",
            "기본 DNS는 대상 도메인을, 노드 DNS는 프록시 주소를 조회합니다. 비워 두면 계정 설정을 유지합니다. DNS 서비스가 조회 도메인을 볼 수 있습니다.",
            "通常の DNS は宛先を、ノード DNS はプロキシのホスト名を解決します。空欄ならアカウント設定を維持します。問い合わせ先にはドメインが伝わります。",
            "DNS chung phân giải đích. DNS nút phân giải máy chủ proxy. Để trống để giữ thiết lập tài khoản. Hãy chọn dịch vụ tin cậy vì dịch vụ có thể xem tên miền.",
            "DNS عمومی نام مقصد و DNS گره نشانی پراکسی را پیدا می‌کند. برای حفظ تنظیمات حساب، قسمت گره را خالی بگذارید. سرویس DNS دامنه‌های درخواستی را می‌بیند."
        }},
        {u"智能优选", {
            "在当前组未排除的节点中，结合本轮延迟与近 7 天的稳定性选线。稳健减少切换，均衡兼顾两者，灵敏更重视当前延迟。右键节点查看历史。",
            "Eligible nodes in this group are ranked by current latency and seven-day stability. Conservative switches less, Balanced weighs both, and Responsive favors recent speed. Right-click a node for history.",
            "在目前群組未排除的節點中，依本輪延遲與近 7 天穩定性選線。穩健減少切換，均衡兼顧兩者，靈敏更重視目前延遲。右鍵節點查看紀錄。",
            "현재 그룹에서 제외되지 않은 노드의 지연 시간과 7일간 안정성을 비교합니다. 안정 모드는 전환 횟수를 줄이고, 민감 모드는 현재 속도를 우선합니다. 기록은 노드를 우클릭하세요.",
            "このグループの候補を現在の遅延と直近 7 日間の安定性で比較します。安定重視は切り替えを抑え、応答重視は現在の速度を優先します。履歴は右クリックで表示します。",
            "So sánh độ trễ hiện tại và độ ổn định trong 7 ngày của các máy chủ đủ điều kiện. Chế độ ổn định ít đổi máy chủ hơn, chế độ nhạy ưu tiên tốc độ hiện tại. Nhấp chuột phải để xem lịch sử.",
            "گره‌های مجاز این گروه بر اساس تأخیر فعلی و پایداری هفت روز اخیر مقایسه می‌شوند. حالت پایدار کمتر تغییر می‌کند و حالت حساس سرعت فعلی را در اولویت می‌گذارد. برای دیدن سابقه روی گره راست‌کلیک کنید."
        }},
        {u"订阅自动选择", {
            "内核按订阅设置定期选线。点选节点会将它固定，内核运行时点击「恢复自动选择」即可解除。",
            "The core selects a node at intervals set by your subscription. To unpin a manually selected node, use Resume auto while the core is running.",
            "核心依訂閱設定定期選擇節點。點選節點會將它固定，核心執行時按「恢復自動選擇」即可解除。",
            "코어가 구독에 설정된 주기에 따라 노드를 선택합니다. 노드를 직접 선택하면 고정되며 코어 실행 중에 ‘자동 선택 복원’을 누르면 해제됩니다.",
            "コアが購読設定に従って定期的にノードを選びます。手動で選ぶと固定され、コアの実行中に「自動選択に戻す」で解除できます。",
            "Lõi chọn máy chủ theo chu kỳ của gói đăng ký. Chọn thủ công để ghim máy chủ, rồi dùng «Khôi phục tự động» khi lõi đang chạy để bỏ ghim.",
            "هسته در بازه‌های تعیین‌شده در اشتراک، گره را انتخاب می‌کند. انتخاب دستی گره را ثابت می‌کند و هنگام اجرای هسته با «بازگشت به خودکار» می‌توانید آن را آزاد کنید."
        }},
        {u"轻量模式", {
            "隐藏窗口并释放页面内存，代理和流量统计继续运行。点击托盘图标即可恢复界面。",
            "Hides the window and frees memory while the proxy and traffic tracking keep running. Click the tray icon to reopen the window.",
            "隱藏視窗並釋放頁面記憶體，代理與流量統計持續運作。按一下系統匣圖示即可恢復介面。",
            "창을 숨기고 화면에 사용된 메모리를 비워도 프록시와 트래픽 집계는 계속 작동합니다. 트레이 아이콘을 누르면 창이 다시 열립니다.",
            "ウィンドウを隠して画面のメモリを解放し、プロキシと通信量の集計は続けます。トレイアイコンをクリックすると画面に戻れます。",
            "Ẩn cửa sổ và giải phóng bộ nhớ giao diện trong khi proxy và thống kê lưu lượng vẫn hoạt động. Nhấp vào biểu tượng khay hệ thống để mở lại.",
            "پنجره پنهان و حافظهٔ صفحات آزاد می‌شود و پروکسی و ثبت ترافیک به کار ادامه می‌دهند. برای باز کردن پنجره روی نماد برنامه کنار ساعت کلیک کنید."
        }},
        {u"自启时自动连接", {
            "登录 Windows 时，即使上次主动断开，也会尝试按上次成功连接的节点或策略重连。手动打开客户端不会触发此功能。",
            "At Windows sign-in, MaoLink tries the last successful node or selection policy even if you disconnected manually. Opening the app yourself skips this step.",
            "登入 Windows 時，即使上次主動中斷，也會嘗試用上次連線成功的節點或策略重新連線。手動開啟程式不會觸發此功能。",
            "직접 연결을 끊었더라도 Windows 로그인 시 마지막으로 연결에 성공한 노드나 선택 방식으로 재연결을 시도합니다. 앱을 직접 열면 이 기능은 작동하지 않습니다.",
            "前回手動で切断していても、Windows へのサインイン時に最後に接続できたノードまたは選択方法で再接続を試みます。アプリを手動で開いた場合は実行しません。",
            "Khi bạn đăng nhập Windows, MaoLink thử kết nối bằng máy chủ hoặc cách chọn thành công gần nhất, kể cả khi bạn chủ động ngắt kết nối. Mở ứng dụng thủ công sẽ bỏ qua bước này.",
            "هنگام ورود به ویندوز، حتی پس از قطع دستی، برنامه با گره یا روش انتخاب آخرین اتصال موفق برای اتصال تلاش می‌کند. با باز کردن دستی برنامه این کار انجام نمی‌شود."
        }},
        {u"异常退出后重连", {
            "手动打开 MaoLink 时，尝试恢复因程序异常退出而中断的连接。正常退出或主动断开后不会重连。",
            "When you reopen MaoLink manually, it tries to restore a connection interrupted by a crash. A normal exit or manual disconnect skips recovery.",
            "手動開啟 MaoLink 時，嘗試恢復因程式異常結束而中斷的連線。正常結束或主動中斷後不會重新連線。",
            "MaoLink를 직접 열면 비정상 종료로 끊긴 연결을 복구합니다. 정상 종료하거나 직접 연결을 끊었다면 재연결하지 않습니다.",
            "MaoLink を手動で開くと、異常終了で切れた接続の復旧を試みます。正常終了や手動での切断後は再接続しません。",
            "Khi bạn mở lại MaoLink thủ công, ứng dụng thử khôi phục kết nối bị gián đoạn do sự cố. Tính năng này bỏ qua lần thoát bình thường hoặc ngắt kết nối chủ động.",
            "وقتی MaoLink را دستی باز می‌کنید، برنامه برای بازیابی اتصالی که بر اثر خرابی قطع شده تلاش می‌کند. پس از خروج عادی یا قطع دستی، اتصال بازیابی نمی‌شود."
        }},
        {u"终端代理", {
            "从这里打开的新终端及其子进程会继承 HTTP 和 HTTPS 代理，系统环境变量保持不变。已有终端需粘贴并执行复制的命令。",
            "Terminals opened here and their child processes inherit HTTP and HTTPS proxy settings without changing system variables. In an existing terminal, run the copied command.",
            "從這裡開啟的新終端機及其子程序會繼承 HTTP 和 HTTPS 代理，系統環境變數維持不變。已開啟的終端機需貼上並執行複製的命令。",
            "여기서 연 새 터미널과 하위 프로세스는 시스템 환경 변수를 바꾸지 않고 HTTP 및 HTTPS 프록시 설정을 상속합니다. 기존 터미널에서는 복사한 명령을 실행하세요.",
            "ここから開いた端末とその子プロセスは、システム環境変数を変えずに HTTP と HTTPS のプロキシ設定を引き継ぎます。既存の端末ではコピーしたコマンドを実行してください。",
            "Terminal mở từ đây và các tiến trình con kế thừa proxy HTTP và HTTPS mà không thay đổi biến môi trường hệ thống. Trong terminal đã mở, hãy chạy lệnh đã sao chép.",
            "ترمینال‌هایی که از اینجا باز می‌کنید و فرایندهای فرزندشان تنظیمات پروکسی HTTP و HTTPS را بدون تغییر متغیرهای محیطی سیستم دریافت می‌کنند. در ترمینال باز، فرمان کپی‌شده را اجرا کنید."
        }},
        {u"节点测速", {
            "测量经节点发送 HTTPS 请求的耗时。统一延迟优先取第二次请求，完整耗时包含首次建连和 TLS 握手。",
            "Unified measures HTTPS latency through a node, preferring the second request. Full time includes the initial connection and TLS handshake.",
            "測量經節點發送 HTTPS 請求的時間。統一延遲優先採用第二次請求，完整耗時包含首次連線及 TLS 交握。",
            "노드를 거치는 HTTPS 요청 시간을 측정합니다. 통합 지연은 두 번째 요청을 우선하고 전체 시간은 초기 연결과 TLS 핸드셰이크를 포함합니다.",
            "ノード経由の HTTPS リクエスト時間を測ります。統一遅延は 2 回目のリクエストを優先し、所要時間は初回の接続と TLS ハンドシェイクを含みます。",
            "Đo thời gian gửi yêu cầu HTTPS qua máy chủ. Chế độ Thống nhất ưu tiên lần thứ hai, còn Tổng thời gian tính cả kết nối ban đầu và bắt tay TLS.",
            "زمان درخواست HTTPS از طریق گره را می‌سنجد. حالت یکپارچه درخواست دوم را در اولویت می‌گذارد و کل زمان شامل برقراری اتصال اولیه و دست‌دهی TLS است."
        }},
        {u"批量测速并发", {
            "决定每次同时测几个节点。并发越高，整轮通常越快，但网络拥挤时可能影响结果，可改为逐个测速。",
            "Sets how many nodes to test at once. More parallel tests usually finish sooner, but Serial can give steadier results on a busy network.",
            "決定一次同時測幾個節點。並行數愈高，整輪通常愈快，網路壅塞時可改為逐一測試，減少干擾。",
            "동시에 측정할 노드 수입니다. 동시 측정 수가 많을수록 보통 빨리 끝나지만 네트워크가 혼잡할 때는 순차 측정이 더 안정적입니다.",
            "同時に測定するノード数を決めます。多いほど通常は早く終わりますが、回線が混雑しているときは順番に測定すると結果が安定します。",
            "Chọn số máy chủ cần đo cùng lúc. Đo song song thường hoàn tất nhanh hơn, nhưng đo lần lượt có thể cho kết quả ổn định hơn khi mạng bận.",
            "تعداد گره‌هایی را تعیین می‌کند که هم‌زمان سنجیده می‌شوند. سنجش هم‌زمان معمولاً سریع‌تر تمام می‌شود، اما در شبکهٔ شلوغ حالت تکی می‌تواند پایدارتر باشد."
        }},
        {u"SOCKS5 出口", {
            "启用后，主代理组和全局代理的流量先经过所选节点，再从 SOCKS5 出口访问目标。自定义规则中选择「落地代理」才会经过该出口。",
            "When enabled, the main group and Global mode use the selected node and then the SOCKS5 exit. In custom rules, choose Exit proxy to use both hops.",
            "啟用後，主代理群組和全域代理的流量先經所選節點，再從 SOCKS5 出口連往目標。自訂規則需選「出口代理」才會經過這個出口。",
            "활성화하면 기본 프록시 그룹과 전체 모드의 트래픽이 선택한 노드를 거쳐 SOCKS5 출구로 나갑니다. 사용자 규칙에서는 ‘출구 프록시’를 선택하세요.",
            "有効にすると、メインのプロキシグループとグローバルの通信は選択したノードを経て SOCKS5 出口を使います。カスタムルールでは「出口プロキシ」を選びます。",
            "Khi bật, lưu lượng của nhóm chính và chế độ Toàn bộ đi qua máy chủ đã chọn rồi đến đầu ra SOCKS5. Trong quy tắc riêng, chọn «Proxy đầu ra» để dùng cả hai chặng.",
            "با فعال‌سازی، ترافیک گروه اصلی و حالت سراسری از گره انتخابی و سپس خروجی SOCKS5 می‌گذرد. برای استفاده از هر دو در قوانین سفارشی، «پروکسی خروجی» را انتخاب کنید."
        }},
        {u"匹配顺序", {
            "规则模式下，第一条匹配的启用规则生效。把具体的例外放在宽泛的规则前面，未匹配时再按订阅规则处理。",
            "In Rule mode, the first matching enabled rule wins, so place exceptions above broader rules. Unmatched requests continue to the subscription rules.",
            "規則模式下，第一條符合且已啟用的規則會生效。將特定例外放在一般規則前面，未符合時再依訂閱規則處理。",
            "규칙 모드에서는 처음 일치하는 활성 규칙이 적용되므로 구체적인 예외를 일반 규칙 위에 두세요. 일치하는 항목이 없으면 구독 규칙을 따릅니다.",
            "ルールモードでは有効なルールのうち最初に一致したものが適用されます。個別の例外は広い条件より上に置き、どれにも一致しない場合は購読ルールに従います。",
            "Chế độ Quy tắc áp dụng quy tắc đang bật đầu tiên phù hợp nên hãy đặt ngoại lệ trước quy tắc chung. Nếu không khớp, ứng dụng xét quy tắc của gói đăng ký.",
            "در حالت قانون، اولین قانون فعال و منطبق اعمال می‌شود. استثناهای خاص را بالاتر از قوانین کلی بگذارید تا اگر هیچ قانونی منطبق نبود، قوانین اشتراک بررسی شوند."
        }},
    };
    for (const auto& topic : topics)
        if (topic.title == title)
            return QString::fromUtf8(topic.text[language >= 0 && language < 7 ? language : 0]);
    return {};
}
} // namespace ui
