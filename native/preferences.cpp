#include "preferences.hpp"
#include "help_text.hpp"
#include "platform.hpp"
#include "widgets.hpp"
#include <array>

namespace ui {
namespace {
struct Choice {
    const char* code;
    const char* name;
};
constexpr Choice languages[] = {{"cn", "中文"},   {"en", "English"},    {"hk", "繁體中文"}, {"kr", "한국어"},
                                {"jp", "日本語"}, {"vn", "Tiếng Việt"}, {"fa", "فارسی"}};
constexpr Choice accents[] = {{"#6555ed", "默认紫"}, {"#0074ff", "经典蓝"}, {"#e11d48", "玫红"},
                              {"#db2777", "粉红"},   {"#9333ea", "紫色"},   {"#4f46e5", "靛蓝"},
                              {"#2563eb", "蓝色"},   {"#0891b2", "青色"},   {"#059669", "翡翠绿"},
                              {"#16a34a", "绿色"},   {"#ea580c", "橙色"},   {"#dc2626", "红色"},
                              {"#525252", "中性灰"}, {"#facc15", "黄色"}};
constexpr auto scope = "覆盖导航、常用操作和部分设置。其余内容保留原文。";
bool saveToDisk = false;
int language = 0, accent = 0;

template <size_t N> int indexOf(const Choice (&choices)[N], const QString& code) {
    for (int i = 0; i < int(N); ++i)
        if (choices[i].code == code)
            return i;
    return 0;
}

// Each row is one complete, fixed UI caption in en, hk, kr, jp, vn and fa.
// Never perform substring replacement on text coming from the user or a server.
const auto& dictionary() {
    // clang-format off
    static const QHash<QString, std::array<const char*, 6>> translations = {
        {"帮助", {"Help", "說明", "도움말", "ヘルプ", "Trợ giúp", "راهنما"}},
        {"工作区", {"Workspace", "工作區", "작업 공간", "ワークスペース", "Không gian", "فضای کار"}},
        {"收起侧栏", {"Collapse sidebar", "收合側欄", "사이드바 접기", "サイドバーを折りたたむ", "Thu gọn thanh bên", "جمع کردن نوار کناری"}},
        {"展开侧栏", {"Expand sidebar", "展開側欄", "사이드바 펼치기", "サイドバーを展開", "Mở rộng thanh bên", "باز کردن نوار کناری"}},
        {"连接概览", {"Home", "連線概覽", "홈", "ホーム", "Trang chủ", "خانه"}},
        {"节点选择", {"Nodes", "節點選擇", "노드 선택", "ノード", "Máy chủ", "گره‌ها"}},
        {"实时连接", {"Connections", "即時連線", "연결 목록", "接続一覧", "Kết nối", "اتصال‌ها"}},
        {"配置与套餐", {"Profile & plan", "設定與方案", "설정과 요금제", "設定とプラン", "Gói & cấu hình", "پروفایل و طرح"}},
        {"订阅管理", {"Subscriptions", "訂閱管理", "구독 관리", "サブスク管理", "Đăng ký", "اشتراک‌ها"}},
        {"订阅", {"Subscriptions", "訂閱", "구독", "サブスクリプション", "Đăng ký", "اشتراک‌ها"}},
        {"返回订阅", {"Back to subscriptions", "返回訂閱", "구독으로 돌아가기", "購読に戻る", "Quay lại đăng ký", "بازگشت به اشتراک‌ها"}},
        {"登录猫猫云", {"Sign in to Maomaoyun", "登入貓貓雲", "Maomaoyun 로그인", "Maomaoyun にログイン", "Đăng nhập Maomaoyun", "ورود به Maomaoyun"}},
        {"重新登录猫猫云", {"Sign in to Maomaoyun again", "重新登入貓貓雲", "Maomaoyun 다시 로그인", "Maomaoyun に再ログイン", "Đăng nhập lại Maomaoyun", "ورود دوباره به Maomaoyun"}},
        {"添加第一份订阅", {"Add your first subscription", "新增第一個訂閱", "첫 구독 추가", "最初の購読を追加", "Thêm đăng ký đầu tiên", "اولین اشتراک را اضافه کنید"}},
        {"手动订阅", {"Manual subscriptions", "手動訂閱", "수동 구독", "手動で追加した購読", "Đăng ký thủ công", "اشتراک‌های دستی"}},
        {"应用", {"App", "應用", "앱", "アプリ", "Ứng dụng", "برنامه"}},
        {"订阅列表", {"Subscription list", "訂閱清單", "구독 목록", "購読一覧", "Danh sách đăng ký", "فهرست اشتراک‌ها"}},
        {"当前订阅：%1", {"Current subscription: %1", "目前訂閱：%1", "현재 구독: %1", "現在の購読：%1", "Đăng ký hiện tại: %1", "اشتراک فعلی: %1"}},
        {"登录订阅", {"Account subscription", "帳號訂閱", "계정 구독", "アカウントの購読", "Đăng ký theo tài khoản", "اشتراک حساب کاربری"}},
        {"已登录", {"Signed in", "已登入", "로그인됨", "ログイン済み", "Đã đăng nhập", "وارد شده‌اید"}},
        {"展开", {"Expand", "展開", "펼치기", "展開", "Mở rộng", "باز کردن"}},
        {"收起", {"Collapse", "收合", "접기", "折りたたむ", "Thu gọn", "جمع کردن"}},
        {"订阅链接或配置文本", {"Subscription URL or config", "訂閱連結或設定文字", "구독 링크 또는 설정 내용", "購読リンクまたは設定テキスト", "Liên kết hoặc cấu hình", "پیوند اشتراک یا متن پیکربندی"}},
        {"从电脑导入", {"Import from this PC", "從電腦匯入", "PC에서 가져오기", "この PC から読み込む", "Nhập từ máy tính", "وارد کردن از رایانه"}},
        {"登录导入", {"Sign in to import", "登入匯入", "로그인 후 가져오기", "ログインして取得", "Đăng nhập để nhập", "ورود و دریافت"}},
        {"链接或粘贴", {"Link or paste", "連結或貼上", "링크 또는 붙여넣기", "リンク・貼り付け", "Liên kết hoặc dán", "پیوند یا جای‌گذاری"}},
        {"粘贴", {"Paste", "貼上", "붙여넣기", "貼り付け", "Dán", "جای‌گذاری"}},
        {"保存订阅", {"Save subscription", "儲存訂閱", "구독 저장", "購読を保存", "Lưu đăng ký", "ذخیرهٔ اشتراک"}},
        {"按 Ctrl+V 粘贴订阅链接或配置", {"Press Ctrl+V to paste a subscription URL or configuration", "按 Ctrl+V 貼上訂閱連結或設定", "Ctrl+V를 눌러 구독 링크나 설정을 붙여넣으세요", "Ctrl+V で購読リンクや設定を貼り付けます", "Nhấn Ctrl+V để dán liên kết đăng ký hoặc cấu hình", "برای جای‌گذاری پیوند اشتراک یا پیکربندی، Ctrl+V را فشار دهید"}},
        {"剪贴板中没有可粘贴的文本。", {"There’s no text to paste from the clipboard.", "剪貼簿中沒有可貼上的文字。", "클립보드에 붙여넣을 텍스트가 없습니다.", "クリップボードに貼り付けられるテキストがありません。", "Bộ nhớ tạm không có văn bản để dán.", "متنی برای جای‌گذاری در کلیپ‌بورد نیست."}},
        {"本地文件", {"Local file", "本機檔案", "로컬 파일", "ローカルファイル", "Tệp cục bộ", "فایل محلی"}},
        {"使用缓存", {"Use cache", "使用快取", "캐시 사용", "キャッシュを使用", "Dùng bản lưu", "نسخهٔ ذخیره‌شده"}},
        {"同步并切换", {"Sync and switch", "同步並切換", "동기화 후 전환", "同期して切り替え", "Đồng bộ và chuyển", "همگام‌سازی و تغییر"}},
        {"退出账号", {"Sign out", "登出帳號", "로그아웃", "ログアウト", "Đăng xuất", "خروج از حساب"}},
        {"已选中", {"Selected", "已選取", "선택됨", "選択中", "Đã chọn", "انتخاب‌شده"}},
        {"选择配置文件", {"Choose a file", "選擇設定檔", "파일 선택", "ファイルを選択", "Chọn tệp", "انتخاب فایل"}},
        {"订阅名称（可选）", {"Subscription name (optional)", "訂閱名稱（選填）", "구독 이름(선택)", "購読名（任意）", "Tên đăng ký (tùy chọn)", "نام اشتراک (اختیاری)"}},
        {"切换", {"Switch", "切換", "전환", "切り替え", "Chuyển", "تغییر"}},
        {"更新", {"Update", "更新", "업데이트", "更新", "Cập nhật", "به‌روزرسانی"}},
        {"重命名", {"Rename", "重新命名", "이름 변경", "名前を変更", "Đổi tên", "تغییر نام"}},
        {"删除", {"Remove", "刪除", "삭제", "削除", "Xóa", "حذف"}},
        {"内核与网络", {"Core and network", "核心與網路", "코어 및 네트워크", "コアとネットワーク", "Lõi và mạng", "هسته و شبکه"}},
        {"网站测试与 IP", {"Sites and IP", "網站測試與 IP", "사이트 테스트 및 IP", "サイトテストと IP", "Kiểm tra web và IP", "آزمون سایت و IP"}},
        {"DNS 覆写", {"DNS override", "覆寫 DNS", "DNS 재정의", "DNS の上書き", "Ghi đè DNS", "جایگزینی DNS"}},
        {"用户模式", {"User mode", "使用者模式", "사용자 모드", "ユーザーモード", "Người dùng", "حالت کاربر"}},
        {"服务模式", {"Service mode", "服務模式", "서비스 모드", "サービスモード", "Dịch vụ", "حالت سرویس"}},
        {"保存设置", {"Save settings", "儲存設定", "설정 저장", "設定を保存", "Lưu cài đặt", "ذخیرهٔ تنظیمات"}},
        {"撤销修改", {"Discard changes", "捨棄變更", "변경 취소", "変更を破棄", "Hủy thay đổi", "لغو تغییرات"}},
        {"导出诊断日志", {"Export diagnostics", "匯出診斷記錄", "진단 로그 내보내기", "診断ログを出力", "Xuất nhật ký chẩn đoán", "خروجی گزارش عیب‌یابی"}},
        {"记录级别", {"Log level", "記錄層級", "로그 수준", "ログレベル", "Mức ghi nhật ký", "سطح گزارش"}},
        {"查询 IP", {"Check IP", "查詢 IP", "IP 조회", "IP 確認", "Tra IP", "بررسی IP"}},
        {"批量测试", {"Test list", "批次測試", "일괄 테스트", "一括テスト", "Thử cả danh sách", "آزمون گروهی"}},
        {"测试选中", {"Test selected", "測試所選", "선택 항목 테스트", "選択項目をテスト", "Thử mục đã chọn", "آزمون انتخاب"}},
        {"运行模式", {"Run mode", "執行模式", "실행 모드", "実行モード", "Chế độ chạy", "حالت اجرا"}},
        {"内核运行模式", {"Core mode", "核心執行模式", "코어 실행 모드", "コアの実行モード", "Chế độ chạy lõi", "حالت اجرای هسته"}},
        {"公网 IP", {"Public IP", "公用 IP", "공인 IP", "公開 IP", "IP công cộng", "IP عمومی"}},
        {"网站测试", {"Site tests", "網站測試", "사이트 테스트", "サイトテスト", "Kiểm tra web", "آزمون سایت"}},
        {"安装并启动", {"Install and start", "安裝並啟動", "설치 후 시작", "インストールして起動", "Cài và chạy", "نصب و اجرا"}},
        {"启动服务", {"Start service", "啟動服務", "서비스 시작", "サービスを開始", "Chạy dịch vụ", "شروع سرویس"}},
        {"停止服务", {"Stop service", "停止服務", "서비스 중지", "サービスを停止", "Dừng dịch vụ", "توقف سرویس"}},
        {"卸载服务", {"Uninstall service", "解除安裝服務", "서비스 제거", "サービスを削除", "Gỡ dịch vụ", "حذف سرویس"}},
        {"刷新状态", {"Refresh status", "重新整理狀態", "상태 새로 고침", "状態を更新", "Cập nhật trạng thái", "به‌روزرسانی وضعیت"}},
        {"订阅名称", {"Subscription name", "訂閱名稱", "구독 이름", "購読名", "Tên đăng ký", "نام اشتراک"}},
        {"输入网站域名，如 example.com", {"Domain, e.g. example.com", "輸入網域，如 example.com", "도메인 입력 (예: example.com)", "ドメインを入力（例 example.com）", "Tên miền, ví dụ example.com", "دامنه مانند example.com"}},
        {"内核、运行模式、DNS 与 IPv6", {"Core, run mode, DNS and IPv6", "核心、執行模式、DNS 與 IPv6", "코어, 실행 모드, DNS 및 IPv6", "コア、実行モード、DNS、IPv6", "Lõi, chế độ chạy, DNS và IPv6", "هسته، حالت اجرا، DNS و IPv6"}},
        {"站点连通性与公网 IP 查询", {"Test websites and check your public IP", "測試網站連線及查詢公用 IP", "사이트 연결 및 공인 IP 확인", "サイトへの接続と公開 IP を確認", "Kiểm tra kết nối web và IP công cộng", "آزمون اتصال سایت و بررسی IP عمومی"}},
        {"分级查看与导出诊断日志", {"Filter logs and export diagnostics", "依層級檢視並匯出診斷記錄", "로그 필터링 및 진단 로그 내보내기", "ログの絞り込みと診断ログの出力", "Lọc và xuất nhật ký chẩn đoán", "فیلتر و دریافت گزارش عیب‌یابی"}},
        {"该选项仅在用户模式下生效", {"Applies only in user mode", "僅於使用者模式生效", "사용자 모드에서만 적용됩니다", "ユーザーモードでのみ有効です", "Chỉ áp dụng ở chế độ người dùng", "فقط در حالت کاربر اعمال می‌شود"}},
        {"只影响内核，关闭后使用默认解析和订阅的节点 DNS", {"Core only. Turn off to use the default DNS and your subscription’s node DNS.", "僅影響核心。關閉後使用預設解析及訂閱的節點 DNS。", "코어에만 적용됩니다. 끄면 기본 DNS와 구독의 노드 DNS를 사용합니다.", "コアのみが対象です。オフにすると既定の DNS と購読のノード用 DNS を使います。", "Chỉ áp dụng cho lõi. Tắt để dùng DNS mặc định và DNS máy chủ của đăng ký.", "فقط روی هسته اثر دارد. با خاموش کردن، DNS پیش‌فرض و DNS گره‌های اشتراک استفاده می‌شود."}},
        {"允许内核解析 IPv6 地址，不更改 Windows 网卡设置", {"Resolve IPv6 addresses in the core without changing Windows adapter settings", "允許核心解析 IPv6 位址，不變更 Windows 網路介面卡設定", "Windows 어댑터 설정을 변경하지 않고 코어에서 IPv6 주소를 확인합니다", "Windows のアダプター設定を変えずにコアで IPv6 アドレスを解決します", "Lõi phân giải địa chỉ IPv6 mà không đổi cài đặt mạng Windows", "هسته آدرس‌های IPv6 را بدون تغییر تنظیمات کارت شبکهٔ Windows پیدا می‌کند"}},
        {"任选一种方式导入节点，再到「连接概览」开启连接。手动导入无需登录。", {"Choose how to import nodes, then connect from Home. Manual imports need no account.", "選擇一種方式匯入節點，再到「連線概覽」連線。手動匯入無需登入。", "노드를 가져온 후 홈에서 연결하세요. 수동 가져오기에는 로그인이 필요 없습니다.", "ノードを取り込んだらホームから接続できます。手動での取り込みにログインは不要です。", "Chọn cách nhập máy chủ rồi kết nối từ Trang chủ. Nhập thủ công không cần đăng nhập.", "گره‌ها را وارد کنید و از صفحهٔ خانه متصل شوید. ورود دستی نیازی به حساب ندارد."}},
        {"登录账号，同步节点和分流规则", {"Sign in to sync nodes and routing rules", "登入帳號，同步節點和分流規則", "로그인하여 노드와 라우팅 규칙 동기화", "ログインしてノードとルールを同期", "Đăng nhập để đồng bộ máy chủ và quy tắc định tuyến", "برای همگام‌سازی گره‌ها و قوانین مسیریابی وارد شوید"}},
        {"已登录，切回后可查看套餐和用量", {"Signed in. Switch back for plan and usage.", "已登入，切回後可查看方案和用量", "로그인됨. 전환하면 요금제와 사용량을 볼 수 있습니다.", "ログイン済み。切り替えるとプランと使用量を確認できます。", "Đã đăng nhập. Chuyển lại để xem gói và lưu lượng.", "وارد شده‌اید. برای دیدن طرح و مصرف به حساب برگردید."}},
        {"暂无可用节点，请同步配置", {"No nodes yet. Sync your profile.", "暫無可用節點，請同步設定", "사용 가능한 노드가 없습니다. 설정을 동기화하세요.", "利用可能なノードがありません。設定を同期してください。", "Chưa có máy chủ. Hãy đồng bộ cấu hình.", "گره‌ای در دسترس نیست. پیکربندی را همگام کنید."}},
        {"断开连接后可同步配置", {"Disconnect to sync your profile", "中斷連線後可同步設定", "연결 해제 후 설정을 동기화할 수 있습니다", "切断すると設定を同期できます", "Ngắt kết nối để đồng bộ cấu hình", "برای همگام‌سازی پیکربندی اتصال را قطع کنید"}},
        {"同步账号的节点和分流规则", {"Sync the account’s nodes and routing rules", "同步帳號的節點和分流規則", "계정의 노드 및 라우팅 규칙 동기화", "アカウントのノードとルールを同期", "Đồng bộ máy chủ và quy tắc định tuyến của tài khoản", "همگام‌سازی گره‌ها و قوانین مسیریابی حساب"}},
        {"粘贴 HTTPS 订阅地址、节点链接、YAML 或 sing-box JSON。", {"Paste an HTTPS subscription URL, node links, YAML or sing-box JSON.", "貼上 HTTPS 訂閱網址、節點連結、YAML 或 sing-box JSON。", "HTTPS 구독 주소, 노드 링크, YAML 또는 sing-box JSON을 붙여넣으세요.", "HTTPS 購読 URL、ノードリンク、YAML、sing-box JSON を貼り付けます。", "Dán URL đăng ký HTTPS, liên kết máy chủ, YAML hoặc sing-box JSON.", "نشانی اشتراک HTTPS، پیوند گره، YAML یا JSON مربوط به sing-box را جای‌گذاری کنید."}},
        {"选择 YAML、YML、JSON、TXT 或 CONF 文件。", {"Choose a YAML, YML, JSON, TXT or CONF file.", "選擇 YAML、YML、JSON、TXT 或 CONF 檔案。", "YAML, YML, JSON, TXT 또는 CONF 파일을 선택하세요.", "YAML、YML、JSON、TXT、CONF のファイルを選択します。", "Chọn tệp YAML, YML, JSON, TXT hoặc CONF.", "فایل YAML، YML، JSON، TXT یا CONF را انتخاب کنید."}},
        {"导入后会选中这份订阅。订阅地址和节点配置可能包含凭据，请勿分享。", {"The imported subscription will be selected. Keep its URL and node settings private as they may contain credentials.", "匯入後會選取此訂閱。訂閱網址和節點設定可能包含憑證，請勿分享。", "가져온 구독이 선택됩니다. 주소와 노드 설정에 인증 정보가 포함될 수 있으니 공유하지 마세요.", "読み込んだ購読が選択されます。URL やノード設定に認証情報が含まれる場合があるため、共有しないでください。", "Đăng ký vừa nhập sẽ được chọn. Không chia sẻ địa chỉ và cấu hình máy chủ vì chúng có thể chứa thông tin xác thực.", "اشتراک واردشده انتخاب می‌شود. نشانی اشتراک و تنظیمات گره ممکن است اطلاعات ورود داشته باشند. آن‌ها را به اشتراک نگذارید."}},
        {"也可选择本地文件，支持 YAML、YML、sing-box JSON、TXT 和 CONF。", {"You can also choose a local YAML, YML, sing-box JSON, TXT or CONF file.", "也可選擇本機檔案，支援 YAML、YML、sing-box JSON、TXT 和 CONF。", "로컬 YAML, YML, sing-box JSON, TXT, CONF 파일도 선택할 수 있습니다.", "ローカルの YAML、YML、sing-box JSON、TXT、CONF ファイルも選択できます。", "Bạn cũng có thể chọn tệp YAML, YML, sing-box JSON, TXT hoặc CONF trên máy.", "می‌توانید فایل محلی YAML، YML، JSON مربوط به sing-box، TXT یا CONF را نیز انتخاب کنید."}},
        {"粘贴 HTTPS 订阅地址、节点链接、Mihomo / Clash YAML 或 sing-box JSON", {"Paste an HTTPS subscription URL, node links, Mihomo / Clash YAML or sing-box JSON", "貼上 HTTPS 訂閱網址、節點連結、Mihomo / Clash YAML 或 sing-box JSON", "HTTPS 구독 주소, 노드 링크, Mihomo / Clash YAML 또는 sing-box JSON 붙여넣기", "HTTPS 購読 URL、ノードリンク、Mihomo / Clash YAML、sing-box JSON を貼り付け", "Dán URL đăng ký HTTPS, liên kết máy chủ, Mihomo / Clash YAML hoặc sing-box JSON", "نشانی اشتراک HTTPS، پیوند گره، YAML مربوط به Mihomo / Clash یا JSON مربوط به sing-box را جای‌گذاری کنید"}},
        {"可单独保存 HTTPS 订阅、节点链接和本地配置，退出账号后仍可使用。", {"HTTPS subscriptions, node links and local files are saved separately and remain available after sign-out.", "HTTPS 訂閱、節點連結和本機設定會獨立儲存，登出後仍可使用。", "HTTPS 구독, 노드 링크, 로컬 설정은 별도로 저장되어 로그아웃 후에도 사용할 수 있습니다.", "HTTPS 購読、ノードリンク、ローカル設定は別に保存され、ログアウト後も使えます。", "Đăng ký HTTPS, liên kết máy chủ và cấu hình cục bộ được lưu riêng và vẫn dùng được sau khi đăng xuất.", "اشتراک‌های HTTPS، پیوندهای گره و تنظیمات محلی جداگانه ذخیره می‌شوند و پس از خروج نیز در دسترس هستند."}},
        {"请先断开连接", {"Disconnect first", "請先中斷連線", "먼저 연결을 해제하세요", "先に切断してください", "Hãy ngắt kết nối trước", "ابتدا اتصال را قطع کنید"}},
        {"新订阅只会保存到列表，不影响当前连接。订阅地址和节点配置可能包含凭据，请勿分享。", {"New subscriptions are saved to the list without affecting your connection. Keep URLs and node settings private as they may contain credentials.", "新訂閱只會儲存到清單，不影響目前的連線。訂閱網址和節點設定可能包含憑證，請勿分享。", "새 구독은 목록에만 저장되며 현재 연결에 영향을 주지 않습니다. 구독 주소와 노드 설정에 인증 정보가 포함될 수 있으니 공유하지 마세요.", "新しい購読は一覧にのみ保存され、現在の接続には影響しません。購読 URL やノード設定には認証情報が含まれる場合があるため、共有しないでください。", "Đăng ký mới chỉ được lưu vào danh sách và không ảnh hưởng đến kết nối hiện tại. Không chia sẻ URL đăng ký và cấu hình máy chủ vì chúng có thể chứa thông tin xác thực.", "اشتراک جدید فقط در فهرست ذخیره می‌شود و بر اتصال فعلی اثری ندارد. نشانی اشتراک و تنظیمات گره ممکن است حاوی اطلاعات ورود باشند. آن‌ها را به اشتراک نگذارید."}},
        {"这是当前订阅。如需刷新，请展开当前订阅并点「更新」。", {"This subscription is already selected. Expand it and click “Update” to refresh it.", "這是目前的訂閱。如需重新整理，請展開目前的訂閱並按「更新」。", "현재 사용 중인 구독입니다. 새로 고치려면 구독을 펼치고 ‘업데이트’를 누르세요.", "現在選択中の購読です。展開して「更新」をクリックしてください。", "Đây là đăng ký hiện tại. Mở rộng đăng ký và nhấn “Cập nhật” để làm mới.", "این اشتراک فعلی شماست. برای تازه‌سازی، آن را باز کنید و روی «به‌روزرسانی» کلیک کنید."}},
        {"保存后不切换订阅，当前连接保持不变。", {"Saving keeps your current subscription and connection unchanged.", "儲存後不會切換訂閱，目前的連線維持不變。", "저장해도 구독이 전환되지 않으며 현재 연결은 유지됩니다.", "保存しても購読は切り替わらず、現在の接続は維持されます。", "Thao tác lưu không chuyển đăng ký và vẫn giữ nguyên kết nối hiện tại.", "با ذخیره کردن، اشتراک و اتصال فعلی تغییر نمی‌کنند."}},
        {"已添加订阅，当前连接保持不变。", {"Subscription added. Your connection is unchanged.", "已新增訂閱，目前的連線維持不變。", "구독을 추가했습니다. 현재 연결은 유지됩니다.", "購読を追加しました。現在の接続は維持されています。", "Đã thêm đăng ký. Kết nối hiện tại vẫn được giữ nguyên.", "اشتراک اضافه شد. اتصال فعلی تغییری نکرد."}},
        {"订阅已更新", {"Subscription updated", "訂閱已更新", "구독이 업데이트되었습니다", "購読を更新しました", "Đã cập nhật đăng ký", "اشتراک به‌روز شد"}},
        {"删除订阅", {"Delete subscription", "刪除訂閱", "구독 삭제", "購読を削除", "Xóa đăng ký", "حذف اشتراک"}},
        {"手动更新", {"Manual update", "手動更新", "수동 갱신", "手動更新", "Thủ công", "به‌روزرسانی دستی"}},
        {"每 %1 小时", {"Every %1 h", "每 %1 小時", "%1시간마다", "%1 時間ごと", "Mỗi %1 giờ", "هر %1 ساعت"}},
        {"导出格式", {"Export format", "匯出格式", "내보내기 형식", "出力形式", "Định dạng xuất", "قالب خروجی"}},
        {"本地快照", {"Local snapshot", "本機快照", "로컬 스냅샷", "ローカル保存", "Bản lưu cục bộ", "نسخهٔ محلی"}},
        {"粘贴导入", {"Pasted", "貼上匯入", "붙여넣기", "貼り付け", "Đã dán", "جای‌گذاری‌شده"}},
        {"%1 个节点", {"%1 nodes", "%1 個節點", "노드 %1개", "ノード %1 件", "%1 máy chủ", "%1 گره"}},
        {"尚无更新记录", {"Never updated", "尚無更新記錄", "업데이트 기록 없음", "未更新", "Chưa cập nhật", "هنوز به‌روزرسانی نشده"}},
        {"自动更新间隔", {"Update interval", "自動更新間隔", "자동 업데이트 간격", "自動更新の間隔", "Chu kỳ cập nhật", "فاصلهٔ به‌روزرسانی خودکار"}},
        {"上次更新失败，已保留可用配置。", {"Update failed. The previous configuration was kept.", "上次更新失敗，已保留可用設定。", "업데이트에 실패하여 이전 설정을 유지했습니다.", "更新に失敗したため、以前の設定を保持しました。", "Cập nhật thất bại. Cấu hình cũ được giữ lại.", "به‌روزرسانی ناموفق بود. تنظیمات قبلی حفظ شد."}},
        {"自动更新仅在应用运行时执行。当前订阅会等内核停止并回到连接概览后更新。", {"Updates run while the app is open. The selected subscription updates on Home when the core is stopped.", "僅在應用程式執行時更新。當前訂閱將在核心停止並返回連線概覽後更新。", "앱 실행 중에만 업데이트합니다. 선택한 구독은 코어가 중지되고 홈으로 돌아왔을 때 업데이트됩니다.", "アプリ起動中のみ更新します。選択中の購読はコア停止後にホームで更新されます。", "Chỉ tự cập nhật khi ứng dụng đang chạy. Đăng ký đã chọn sẽ cập nhật ở Trang chủ khi lõi đã dừng.", "به‌روزرسانی فقط هنگام اجرای برنامه انجام می‌شود. اشتراک انتخابی پس از توقف هسته در صفحهٔ خانه به‌روزرسانی می‌شود."}},
        {"服务中心", {"Services", "服務中心", "서비스", "サービス", "Dịch vụ", "خدمات"}},
        {"运行日志", {"Logs", "執行記錄", "로그", "ログ", "Nhật ký", "گزارش‌ها"}},
        {"代理配置", {"Proxy settings", "代理設定", "프록시 설정", "プロキシ設定", "Cài đặt proxy", "تنظیمات پروکسی"}},
        {"落地代理", {"Exit proxy", "出口代理", "출구 프록시", "出口プロキシ", "Proxy đầu ra", "پروکسی خروجی"}},
        {"自定义规则", {"Custom rules", "自訂規則", "사용자 규칙", "カスタムルール", "Quy tắc riêng", "قوانین سفارشی"}},
        {"我的设备", {"My devices", "我的裝置", "내 기기", "マイデバイス", "Thiết bị của tôi", "دستگاه‌های من"}},
        {"本机流量统计", {"Local traffic", "本機流量統計", "로컬 트래픽", "端末の通信量", "Lưu lượng máy", "مصرف محلی"}},
        {"开机自启", {"Start at login", "開機自動啟動", "로그인 시 시작", "ログイン時に起動", "Mở khi đăng nhập", "اجرا هنگام ورود"}},
        {"登录 Windows 后静默启动到托盘", {"Start in the tray at Windows sign-in", "登入 Windows 後靜默啟動到托盤", "Windows 로그인 시 트레이에서 시작", "Windows サインイン時にトレイで起動", "Chạy trong khay khi đăng nhập Windows", "شروع در سینی سیستم هنگام ورود به ویندوز"}},
        {"自启时自动连接", {"Connect at sign-in", "自動啟動時連線", "로그인 시 자동 연결", "サインイン時に自動接続", "Tự kết nối khi đăng nhập", "اتصال خودکار هنگام ورود"}},
        {"开启开机自启后可用", {"Enable Start at login first", "開啟自動啟動後可用", "로그인 시 시작을 먼저 켜세요", "ログイン時に起動を有効にしてください", "Bật Mở khi đăng nhập trước", "ابتدا اجرای هنگام ورود را فعال کنید"}},
        {"连接上次使用的节点，自动组沿用选线策略", {"Use the last node or its automatic selection policy", "連接上次使用的節點，自動群組沿用選擇策略", "마지막 노드 또는 자동 선택 정책 사용", "前回のノードまたは自動選択設定を使用", "Dùng nút trước hoặc chính sách tự chọn", "استفاده از آخرین گره یا سیاست انتخاب خودکار"}},
        {"自动切换", {"Auto switch", "自動切換", "자동 전환", "自動切替", "Tự chuyển", "تغییر خودکار"}},
        {"跟随系统", {"Follow system", "跟隨系統", "시스템 설정", "システムに従う", "Theo hệ thống", "مطابق سیستم"}},
        {"按时间切换", {"Schedule", "按時間切換", "시간 예약", "時刻で切替", "Theo thời gian", "زمان‌بندی"}},
        {"异常退出后重连", {"Reconnect after a crash", "異常結束後重新連線", "비정상 종료 후 재연결", "異常終了後に再接続", "Kết nối lại sau sự cố", "اتصال دوباره پس از خرابی"}},
        {"仅恢复意外中断的连接，TUN 仍需确认", {"Only restore interrupted sessions. TUN requires confirmation.", "僅恢復意外中斷的連線，TUN 仍需確認", "예기치 않게 끊어진 연결만 복원합니다. TUN은 확인이 필요합니다.", "中断された接続のみ復元します。TUN は確認が必要です。", "Chỉ khôi phục kết nối bị gián đoạn. TUN cần xác nhận.", "فقط اتصال قطع‌شده بازیابی می‌شود. TUN به تأیید نیاز دارد."}},
        {"液态玻璃", {"Liquid Glass", "液態玻璃", "리퀴드 글래스", "リキッドガラス", "Kính lỏng", "شیشه مایع"}},
        {"白天和黑夜均使用半透明面板与柔光边缘", {"Translucent panels and soft highlights in both themes", "明暗主題均使用半透明面板與柔光邊緣", "밝은 모드와 어두운 모드에 반투명 패널과 은은한 테두리 적용", "両テーマで半透明のパネルと柔らかな縁取りを使用", "Bảng mờ và viền sáng dịu ở cả hai giao diện", "پنل‌های نیمه‌شفاف و لبه‌های روشن در هر دو پوسته"}},
        {"自动更新内核", {"Update core automatically", "自動更新核心", "코어 자동 업데이트", "コアの自動更新", "Tự cập nhật lõi", "به‌روزرسانی خودکار هسته"}},
        {"每天检查官方稳定版，自动下载校验，下次启动内核生效", {"Check daily, verify downloads and apply on the next core start", "每日檢查穩定版並下載驗證，下次啟動核心時套用", "매일 안정 버전을 확인하고 다운로드 검증 후 다음 시작 시 적용", "毎日安定版を確認し、検証後に次回のコア起動時に適用", "Kiểm tra hằng ngày, xác minh và áp dụng khi khởi động lại lõi", "بررسی روزانه، تأیید بارگیری و اعمال در اجرای بعدی هسته"}},
        {"检查更新", {"Check for updates", "檢查更新", "업데이트 확인", "更新を確認", "Kiểm tra cập nhật", "بررسی به‌روزرسانی"}},
        {"取消更新", {"Cancel update", "取消更新", "업데이트 취소", "更新を中止", "Hủy cập nhật", "لغو به‌روزرسانی"}},
        {"重启切换", {"Restart to apply", "重啟切換", "재시작 후 전환", "再起動して切替", "Khởi động lại", "راه‌اندازی دوباره"}},
        {"恢复内置", {"Use bundled", "恢復內建", "기본 버전 복원", "内蔵版に戻す", "Dùng bản có sẵn", "نسخه داخلی"}},
        {"语言", {"Language", "語言", "언어", "言語", "Ngôn ngữ", "زبان"}},
        {"主题色", {"Accent color", "主題色", "강조 색상", "テーマカラー", "Màu chủ đề", "رنگ اصلی"}},
        {"关闭方式", {"On close", "關閉方式", "닫을 때", "閉じる時", "Khi đóng", "هنگام بستن"}},
        {"最小化", {"Minimize", "最小化", "최소화", "最小化", "Thu nhỏ", "کوچک کردن"}},
        {"退出程序", {"Quit", "結束程式", "종료", "終了", "Thoát", "خروج"}},
        {"返回", {"Back", "返回", "뒤로", "戻る", "Quay lại", "بازگشت"}},
        {"打开", {"Open", "開啟", "열기", "開く", "Mở", "باز کردن"}},
        {"查看", {"View", "檢視", "보기", "表示", "Xem", "نمایش"}},
        {"进入", {"Open", "進入", "열기", "開く", "Mở", "باز کردن"}},
        {"管理", {"Manage", "管理", "관리", "管理", "Quản lý", "مدیریت"}},
        {"设置", {"Settings", "設定", "설정", "設定", "Cài đặt", "تنظیمات"}},
        {"返回设置", {"Back to settings", "返回設定", "설정으로", "設定に戻る", "Về cài đặt", "بازگشت به تنظیمات"}},
        {"打开设置", {"Open settings", "開啟設定", "설정 열기", "設定を開く", "Mở cài đặt", "باز کردن تنظیمات"}},
        {"外观与语言", {"Appearance", "外觀與語言", "화면과 언어", "外観と言語", "Giao diện", "ظاهر و زبان"}},
        {"启动与关闭", {"Startup & exit", "啟動與關閉", "시작과 종료", "起動と終了", "Khởi động", "شروع و خروج"}},
        {"订阅管理", {"Subscriptions", "訂閱管理", "구독 관리", "購読管理", "Quản lý đăng ký", "مدیریت اشتراک‌ها"}},
        {"设置管理", {"Settings", "設定管理", "설정 관리", "設定管理", "Cài đặt", "مدیریت تنظیمات"}},
        {"网络", {"Network", "網路", "네트워크", "ネットワーク", "Mạng", "شبکه"}},
        {"代理", {"Proxy", "代理", "프록시", "プロキシ", "Proxy", "پروکسی"}},
        {"分流", {"Rules", "分流", "규칙", "ルール", "Quy tắc", "قوانین"}},
        {"常规", {"General", "一般", "일반", "一般", "Chung", "عمومی"}},
        {"工具", {"Tools", "工具", "도구", "ツール", "Công cụ", "ابزارها"}},
        {"开发者选项", {"Developer options", "開發者選項", "개발자 옵션", "開発者向け設定", "Tùy chọn nhà phát triển", "گزینه‌های توسعه‌دهنده"}},
        {"代理与分流", {"Proxy & rules", "代理與分流", "프록시와 규칙", "プロキシと規則", "Proxy và luật", "پروکسی و قوانین"}},
        {"流量与诊断", {"Diagnostics", "流量與診斷", "트래픽과 진단", "通信量と診断", "Chẩn đoán", "ترافیک و عیب‌یابی"}},
        {"打开 MaoLink", {"Open MaoLink", "開啟 MaoLink", "MaoLink 열기", "MaoLink を開く", "Mở MaoLink", "باز کردن MaoLink"}},
        {"退出", {"Quit", "結束", "종료", "終了", "Thoát", "خروج"}},
        {"停止内核", {"Stop core", "停止核心", "코어 중지", "コア停止", "Dừng lõi", "توقف هسته"}},
        {"内核已就绪", {"Core ready", "核心就緒", "코어 준비됨", "コア準備完了", "Lõi sẵn sàng", "هسته آماده است"}},
        {"内核已停止", {"Core stopped", "核心已停止", "코어 중지됨", "コア停止中", "Lõi đã dừng", "هسته متوقف است"}},
        {"内核已就绪 · 未连接", {"Core ready · Offline", "核心就緒 · 未連線", "코어 준비 · 연결 안 됨", "コア準備完了 · 未接続", "Lõi sẵn sàng · Chưa kết nối", "هسته آماده · قطع"}},
        {"本地代理已启用", {"Local proxy active", "本機代理已啟用", "로컬 프록시 사용 중", "ローカルプロキシ有効", "Đã bật proxy cục bộ", "پروکسی محلی فعال"}},
        {"等待同步配置", {"Waiting for profile", "等待同步設定", "설정 동기화 대기", "設定の同期待ち", "Chờ đồng bộ", "در انتظار همگام‌سازی"}},
        {"已连接", {"Connected", "已連線", "연결됨", "接続済み", "Đã kết nối", "متصل"}},
        {"连接时长", {"Duration", "連線時間", "연결 시간", "接続時間", "Thời gian kết nối", "مدت اتصال"}},
        {"本地端口", {"Local port", "本機連接埠", "로컬 포트", "ローカルポート", "Cổng cục bộ", "درگاه محلی"}},
        {"下载", {"Download", "下載", "다운로드", "ダウンロード", "Tải xuống", "دانلود"}},
        {"上方为下载，下方为上传。两条曲线按各自的峰值缩放。", {"Download above, upload below. Each line scales to its own peak.", "上方為下載，下方為上傳。兩條曲線依各自的峰值縮放。", "위는 다운로드, 아래는 업로드입니다. 각 그래프는 자체 최댓값에 맞춰 표시됩니다.", "上はダウンロード、下はアップロードです。各グラフは個別の最大値に合わせて表示されます。", "Tải xuống ở trên, tải lên ở dưới. Mỗi biểu đồ dùng giá trị đỉnh riêng.", "دانلود در بالا و آپلود در پایین است. هر نمودار نسبت به بیشینهٔ خودش مقیاس می‌شود."}},
        {"上传", {"Upload", "上傳", "업로드", "アップロード", "Tải lên", "آپلود"}},
        {"未连接", {"Disconnected", "未連線", "연결 안 됨", "未接続", "Chưa kết nối", "قطع"}},
        {"点击连接", {"Connect", "點選連線", "연결", "接続", "Kết nối", "اتصال"}},
        {"断开连接", {"Disconnect", "中斷連線", "연결 해제", "切断", "Ngắt kết nối", "قطع اتصال"}},
        {"同步配置", {"Sync", "同步設定", "동기화", "同期", "Đồng bộ", "همگام‌سازی"}},
        {"切换节点", {"Switch node", "切換節點", "노드 변경", "ノード切替", "Đổi máy chủ", "تغییر گره"}},
        {"查看配置", {"View profile", "檢視設定", "설정 보기", "設定を表示", "Xem cấu hình", "نمایش پروفایل"}},
        {"路由模式", {"Routing mode", "路由模式", "라우팅 모드", "ルーティング", "Định tuyến", "حالت مسیریابی"}},
        {"规则", {"Rule", "規則", "규칙", "ルール", "Quy tắc", "قانون"}},
        {"全局", {"Global", "全域", "전체", "グローバル", "Toàn bộ", "سراسری"}},
        {"直连", {"Direct", "直連", "직접", "直接", "Trực tiếp", "مستقیم"}},
        {"连接方式", {"Connection type", "連線方式", "연결 방식", "接続方式", "Kiểu kết nối", "نوع اتصال"}},
        {"系统代理", {"System", "系統代理", "시스템", "システム", "Hệ thống", "سیستم"}},
        {"TUN 模式", {"TUN", "TUN 模式", "TUN", "TUN", "TUN", "TUN"}},
        {"仅本地端口", {"Local only", "僅本機連接埠", "로컬 전용", "ローカル", "Cục bộ", "محلی"}},
        {"单组转发，使用所选节点", {"One group via the selected node", "單群組轉送，使用所選節點", "선택한 노드 하나로 전달", "選択中のノード経由で転送", "Một nhóm qua máy chủ đã chọn", "ارسال از گره انتخاب شده"}},
        {"按照配置中的分流规则转发", {"Follow the profile rules", "依設定的分流規則轉送", "설정된 규칙 사용", "設定のルールに従う", "Theo quy tắc cấu hình", "طبق قوانین پروفایل"}},
        {"所有流量使用所选代理组", {"All traffic uses the selected group", "所有流量使用所選代理群組", "선택한 그룹으로 모든 트래픽 전송", "すべて選択中のグループ経由", "Qua nhóm proxy đã chọn", "همه از گروه منتخب عبور می‌کند"}},
        {"所有流量直接连接", {"Send all traffic directly", "所有流量直接連線", "모든 트래픽 직접 연결", "すべて直接接続", "Kết nối trực tiếp tất cả", "ارسال مستقیم همه ترافیک"}},
        {"断开后可切换连接方式", {"Disconnect to change connection type", "中斷後可切換連線方式", "연결 해제 후 변경 가능", "切断してから変更できます", "Ngắt kết nối để thay đổi", "برای تغییر، اتصال را قطع کنید"}},
        {"点击连接后接管 Windows 系统代理", {"Use the Windows proxy when connected", "連線後接管 Windows 系統代理", "연결 시 Windows 프록시 설정", "接続時に Windows のプロキシを設定", "Dùng proxy Windows khi kết nối", "تنظیم پروکسی ویندوز پس از اتصال"}},
        {"启用虚拟网卡，需要管理员权限", {"Virtual adapter · Requires admin rights", "啟用虛擬網卡，需管理員權限", "가상 어댑터 · 관리자 권한 필요", "仮想アダプター・管理者権限が必要", "Card mạng ảo · Cần quyền quản trị", "کارت شبکه مجازی · نیازمند دسترسی مدیر"}},
        {"仅提供 HTTP 和 SOCKS5 端口", {"HTTP and SOCKS5 port only", "僅提供 HTTP 和 SOCKS5 連接埠", "HTTP, SOCKS5 포트만", "HTTP / SOCKS5 ポートのみ", "Chỉ cổng HTTP và SOCKS5", "فقط درگاه HTTP و SOCKS5"}},
        {"主题模式", {"Appearance", "主題模式", "화면 모드", "外観", "Giao diện", "ظاهر"}},
        {"自动模式跟随 Windows 的应用颜色", {"Auto follows the Windows app theme", "自動模式跟隨 Windows 應用程式色彩", "자동은 Windows 앱 테마 사용", "自動では Windows のアプリ設定に従います", "Tự động theo giao diện Windows", "حالت خودکار از پوسته ویندوز پیروی می‌کند"}},
        {"白天", {"Light", "日間", "밝게", "ライト", "Sáng", "روشن"}},
        {"黑夜", {"Dark", "夜間", "어둡게", "ダーク", "Tối", "تیره"}},
        {"自动", {"Auto", "自動", "자동", "自動", "Tự động", "خودکار"}},
        {"覆盖导航、常用操作和部分设置。其余内容保留原文。", {"Covers navigation, common actions and some settings. Other text stays in its original language.", "涵蓋導覽、常用操作及部分設定。其餘內容保留原文。", "메뉴, 주요 작업 및 일부 설정이 번역됩니다. 나머지는 원문으로 표시됩니다.", "ナビゲーション、主な操作、一部設定に適用されます。その他は原文のままです。", "Áp dụng cho menu, thao tác chính và một số cài đặt. Nội dung khác giữ nguyên.", "منوها، کارهای رایج و برخی تنظیمات ترجمه می‌شوند. بقیه متن‌ها به زبان اصلی می‌مانند."}},
        {"偏好未能保存，仅本次有效。", {"Could not save. Changes apply to this session only.", "偏好無法儲存，僅本次有效。", "저장 실패. 이번에만 적용됩니다.", "保存できません。今回のみ有効です。", "Không thể lưu. Chỉ áp dụng cho phiên này.", "ذخیره نشد. فقط در این نشست اعمال می‌شود."}},
        {"节点测速", {"Latency test", "節點測速", "지연 측정", "遅延測定", "Đo độ trễ", "سنجش تأخیر"}},
        {"统一延迟", {"Unified", "統一延遲", "통합 지연", "統一遅延", "Thống nhất", "یکپارچه"}},
        {"完整耗时", {"Full time", "完整耗時", "전체 시간", "所要時間", "Tổng thời gian", "کل زمان"}},
        {"批量测速并发", {"Parallel tests", "批次測速並行數", "동시 측정 수", "並列測定数", "Đo đồng thời", "آزمون همزمان"}},
        {"逐个", {"Serial", "逐一", "순차", "順番", "Lần lượt", "تکی"}},
        {"3 路", {"3", "3 路", "3개", "3 本", "3", "۳"}},
        {"5 路", {"5", "5 路", "5개", "5 本", "5", "۵"}},
        {"运行中", {"Running", "執行中", "실행 중", "実行中", "Đang chạy", "در حال اجرا"}},
        {"已停止", {"Stopped", "已停止", "중지됨", "停止中", "Đã dừng", "متوقف"}},
        {"本地代理端口", {"Local proxy port", "本機代理連接埠", "로컬 프록시 포트", "ローカルポート", "Cổng proxy cục bộ", "درگاه پروکسی محلی"}},
        {"终端代理", {"Terminal proxy", "終端機代理", "터미널 프록시", "端末プロキシ", "Proxy terminal", "پروکسی ترمینال"}},
        {"请先建立受保护的连接，再使用终端代理", {"Connect with protection before using the terminal proxy.", "使用終端機代理前，請先建立受保護的連線。", "터미널 프록시 사용 전에 보호된 연결을 시작하세요.", "保護された接続を開始してから端末プロキシを使用してください。", "Hãy kết nối có bảo vệ trước khi dùng proxy terminal.", "پیش از استفاده از پروکسی ترمینال، اتصال محافظت‌شده برقرار کنید."}},
        {"请选择节点", {"Choose a node", "請選擇節點", "노드를 선택하세요", "ノードを選択", "Chọn máy chủ", "یک گره انتخاب کنید"}},
        {"网络保护可能仍在生效，请重新连接或在设置中解除保护", {"Protection may still be active. Reconnect or turn off protection in Settings.", "網路保護可能仍生效，請重新連線或在設定中解除保護。", "네트워크 보호가 유지되고 있을 수 있습니다. 다시 연결하거나 설정에서 보호를 해제하세요.", "ネットワーク保護が有効な可能性があります。再接続するか設定で保護を解除してください。", "Bảo vệ mạng có thể vẫn bật. Hãy kết nối lại hoặc tắt bảo vệ trong Cài đặt.", "ممکن است محافظت شبکه همچنان فعال باشد. دوباره وصل شوید یا محافظت را در تنظیمات غیرفعال کنید."}},
        {"原节点已不在该组，请重新选择", {"The previous node is no longer in this group. Choose another node.", "原節點已不在此群組，請重新選擇。", "이전 노드가 이 그룹에 없습니다. 다시 선택하세요.", "以前のノードがグループにありません。選び直してください。", "Máy chủ cũ không còn trong nhóm. Hãy chọn lại.", "گره قبلی دیگر در این گروه نیست. دوباره انتخاب کنید."}},
        {"网络保护仍在生效，先用本地配置恢复连接，断开后可同步账号", {"Protection is active. Restoring the saved connection. Sync your account after disconnecting.", "網路保護仍生效，先用本機設定恢復連線，斷線後可同步帳號。", "네트워크 보호가 활성화되어 저장된 설정으로 복구합니다. 연결 해제 후 계정을 동기화하세요.", "ネットワーク保護が有効です。保存済み設定で再接続します。切断後にアカウントを同期できます。", "Đang bảo vệ mạng. Khôi phục kết nối đã lưu. Có thể đồng bộ tài khoản sau khi ngắt kết nối.", "محافظت فعال است. اتصال ذخیره‌شده بازیابی می‌شود. پس از قطع اتصال می‌توانید حساب را همگام کنید."}},
        {"网络保护尚未解除，已暂停账号同步。请先检查服务并重新连接。", {"Protection may still be active. Account sync is paused. Check the service and reconnect.", "網路保護可能仍生效，已暫停帳號同步。請檢查服務並重新連線。", "보호가 유지되어 계정 동기화를 중지했습니다. 서비스를 확인하고 다시 연결하세요.", "ネットワーク保護のためアカウント同期を一時停止しました。サービスを確認して再接続してください。", "Tạm dừng đồng bộ do bảo vệ mạng. Hãy kiểm tra dịch vụ và kết nối lại.", "همگام‌سازی حساب به دلیل محافظت شبکه متوقف شده است. سرویس را بررسی و دوباره متصل شوید."}},
        {"复制命令", {"Copy command", "複製命令", "명령 복사", "コマンドをコピー", "Chép lệnh", "کپی فرمان"}},
        {"复制清除命令", {"Copy reset", "複製清除命令", "해제 명령 복사", "解除コマンド", "Chép lệnh xóa", "کپی فرمان لغو"}},
        {"本机数据", {"Local data", "本機資料", "로컬 데이터", "ローカルデータ", "Dữ liệu máy", "داده‌های محلی"}},
        {"打开文件夹", {"Open folder", "開啟資料夾", "폴더 열기", "フォルダーを開く", "Mở thư mục", "باز کردن پوشه"}},
        {"已开启", {"On", "已開啟", "켜짐", "オン", "Bật", "روشن"}},
        {"已关闭", {"Off", "已關閉", "꺼짐", "オフ", "Tắt", "خاموش"}},
        {"未开启", {"Off", "未開啟", "꺼짐", "オフ", "Tắt", "خاموش"}},
        {"开启", {"On", "開啟", "켜기", "オン", "Bật", "روشن"}},
        {"关闭", {"Off", "關閉", "끄기", "オフ", "Tắt", "خاموش"}},
        {"保存", {"Save", "儲存", "저장", "保存", "Lưu", "ذخیره"}},
        {"取消", {"Cancel", "取消", "취소", "キャンセル", "Hủy", "لغو"}},
        {"确定", {"OK", "確定", "확인", "決定", "Đồng ý", "تأیید"}},
        {"复制", {"Copy", "複製", "복사", "コピー", "Sao chép", "کپی"}},
        {"刷新", {"Refresh", "重新整理", "새로 고침", "更新", "Làm mới", "تازه‌سازی"}},
        {"默认紫", {"MaoLink violet", "預設紫", "기본 보라", "標準の紫", "Tím mặc định", "بنفش پیش‌فرض"}},
        {"经典蓝", {"Classic blue", "經典藍", "클래식 블루", "クラシックブルー", "Xanh cổ điển", "آبی کلاسیک"}},
        {"玫红", {"Rose", "玫紅", "로즈", "ローズ", "Hồng đậm", "رز"}},
        {"粉红", {"Pink", "粉紅", "분홍", "ピンク", "Hồng", "صورتی"}},
        {"紫色", {"Purple", "紫色", "보라", "パープル", "Tím", "ارغوانی"}},
        {"靛蓝", {"Indigo", "靛藍", "남색", "インディゴ", "Chàm", "نیلی"}},
        {"蓝色", {"Blue", "藍色", "파랑", "ブルー", "Xanh lam", "آبی"}},
        {"青色", {"Cyan", "青色", "청록", "シアン", "Xanh lơ", "فیروزه‌ای"}},
        {"翡翠绿", {"Emerald", "翡翠綠", "에메랄드", "エメラルド", "Ngọc lục bảo", "زمردی"}},
        {"绿色", {"Green", "綠色", "녹색", "グリーン", "Xanh lá", "سبز"}},
        {"橙色", {"Orange", "橙色", "주황", "オレンジ", "Cam", "نارنجی"}},
        {"红色", {"Red", "紅色", "빨강", "レッド", "Đỏ", "قرمز"}},
        {"中性灰", {"Neutral", "中性灰", "회색", "グレー", "Xám", "خاکستری"}},
        {"黄色", {"Yellow", "黃色", "노랑", "イエロー", "Vàng", "زرد"}},
        {"账户与应用", {"Account and app", "帳戶與應用程式", "계정 및 앱", "アカウントとアプリ", "Tài khoản và ứng dụng", "حساب و برنامه"}},
        {"关于 MaoLink", {"About MaoLink", "關於 MaoLink", "MaoLink 정보", "MaoLink について", "Giới thiệu MaoLink", "درباره MaoLink"}},
        {"作者", {"Author", "作者", "개발자", "作者", "Tác giả", "پدیدآورنده"}},
        {"bilibili 主页", {"bilibili profile", "bilibili 主頁", "bilibili 프로필", "bilibili プロフィール", "Trang cá nhân bilibili", "صفحهٔ bilibili"}},
        {"无法打开 bilibili 主页，请检查默认浏览器设置。", {"Could not open the bilibili profile. Check your default browser settings.", "無法開啟 bilibili 主頁，請檢查預設瀏覽器設定。", "bilibili 프로필을 열 수 없습니다. 기본 브라우저 설정을 확인하세요.", "bilibili のプロフィールを開けません。既定のブラウザー設定を確認してください。", "Không thể mở trang cá nhân bilibili. Hãy kiểm tra cài đặt trình duyệt mặc định.", "صفحهٔ bilibili باز نشد. تنظیمات مرورگر پیش‌فرض را بررسی کنید."}},
        {"本地端口、终端代理与测速", {"Local port, terminal and latency", "本機連接埠、終端機代理與測速", "로컬 포트, 터미널, 지연 시간", "ポート・端末プロキシ・遅延測定", "Cổng, terminal và độ trễ", "درگاه، ترمینال و تأخیر"}},
        {"公告、套餐、订单与邀请", {"News, plans, orders and invites", "公告、方案、訂單與邀請", "공지, 요금제, 주문 및 초대", "お知らせ・プラン・注文・招待", "Thông báo, gói, đơn và lời mời", "اعلان‌ها، طرح‌ها، سفارش‌ها و دعوت‌ها"}},
        {"查看本次运行记录", {"View current session logs", "檢視本次執行記錄", "현재 세션 로그 보기", "今回のログを表示", "Xem nhật ký phiên này", "مشاهده گزارش این نشست"}},
        {"版本与开源许可", {"Version and licenses", "版本與開源授權", "버전 및 라이선스", "バージョンとライセンス", "Phiên bản và giấy phép", "نسخه و مجوزها"}},
        {"本地代理地址", {"Local proxy address", "本機代理位址", "로컬 프록시 주소", "ローカルプロキシ", "Địa chỉ proxy", "نشانی پروکسی محلی"}},
        {"仅在目标终端中生效", {"Selected shell only", "僅在目標終端機生效", "선택한 터미널에만 적용", "対象端末のみ", "Chỉ áp dụng cho terminal đã chọn", "فقط ترمینال انتخابی"}},
        {"查看登录设备和历史", {"Devices and login history", "檢視登入裝置和歷史", "기기 및 로그인 기록", "端末とログイン履歴", "Thiết bị và lịch sử", "دستگاه‌ها و سابقه ورود"}},
        {"今天、近 7 天和近 30 天", {"Today, past 7 and 30 days", "今天、近 7 天和近 30 天", "오늘, 최근 7일과 30일", "今日、直近 7 日と 30 日", "Hôm nay, 7 và 30 ngày qua", "امروز، ۷ و ۳۰ روز گذشته"}},
        {"软件许可", {"Licenses", "軟體授權", "라이선스", "ライセンス", "Giấy phép", "مجوزها"}},
        {"查看 MaoLink 和第三方组件的许可", {"View MaoLink and third-party licenses", "檢視 MaoLink 和第三方元件的授權", "MaoLink 및 타사 라이선스 보기", "MaoLink とサードパーティのライセンスを表示", "Xem giấy phép của MaoLink và bên thứ ba", "مشاهده مجوزهای MaoLink و اجزای شخص ثالث"}},
        {"复制地址", {"Copy address", "複製位址", "주소 복사", "アドレスをコピー", "Chép địa chỉ", "کپی نشانی"}},
        {"连接", {"Connect", "連線", "연결", "接続", "Kết nối", "اتصال"}},
        {"到托盘", {"Tray", "到托盤", "트레이", "トレイ", "Khay", "سینی"}},
        {"点击右上角关闭按钮时执行", {"Action for the close button", "按下右上角關閉按鈕時執行", "닫기 버튼을 누를 때", "閉じるボタンを押したときの動作", "Khi nhấn nút đóng", "عملکرد دکمه بستن"}},
        {"轻量模式", {"Lightweight mode", "輕量模式", "경량 모드", "軽量モード", "Chế độ nhẹ", "حالت سبک"}},
        {"自动开启后，隐藏到托盘 30 秒即释放页面", {"Auto frees the page after 30 seconds in the tray", "自動開啟後，隱藏到托盤 30 秒即釋放頁面", "트레이에서 30초 후 페이지 자동 해제", "トレイに移動して30秒後に画面を解放", "Tự giải phóng trang sau 30 giây ở khay", "آزادسازی صفحه پس از ۳۰ ثانیه در سینی"}},
        {"自动已开启", {"Auto on", "自動已開啟", "자동 켜짐", "自動オン", "Tự động bật", "خودکار روشن"}},
        {"自动已关闭", {"Auto off", "自動已關閉", "자동 꺼짐", "自動オフ", "Tự động tắt", "خودکار خاموش"}},
        {"立即进入", {"Start now", "立即進入", "지금 시작", "今すぐ開始", "Bắt đầu", "شروع"}},
        {"断开连接后可修改测速方式", {"Disconnect to change how latency is measured", "中斷連線後可修改測速方式", "연결 해제 후 측정 방식 변경", "切断後に測定方法を変更できます", "Ngắt kết nối để đổi cách đo", "برای تغییر روش اندازه‌گیری، اتصال را قطع کنید"}},
        {"统一延迟优先计第二次请求，完整耗时含建连和握手", {"Unified uses the second request when possible. Full time includes connection setup and handshake.", "統一延遲優先計算第二次請求，完整耗時包含連線和交握", "통합은 두 번째 요청을 우선합니다. 전체 시간에는 연결과 핸드셰이크가 포함됩니다.", "統一は2回目の要求を優先し、所要時間には接続とハンドシェイクを含めます。", "Ưu tiên lần yêu cầu thứ hai. Tổng thời gian gồm kết nối và bắt tay.", "حالت یکپارچه درخواست دوم را ترجیح می‌دهد. زمان کامل شامل اتصال و دست‌دهی است."}},
        {"下轮测速生效，网络拥挤时可切换至逐个测速", {"Applies next run. Try serial on a busy network.", "下輪測速生效，網路忙碌時可逐一測速", "다음 측정부터 적용. 혼잡 시 순차 측정 권장", "次回から適用。混雑時は順番に測定できます。", "Áp dụng lần sau. Đo lần lượt khi mạng bận.", "در آزمون بعدی اعمال می‌شود. در شبکه شلوغ از حالت تکی استفاده کنید."}},
        {"HTTP 和 SOCKS5 共用端口", {"Shared by HTTP and SOCKS5", "HTTP 和 SOCKS5 共用連接埠", "HTTP 및 SOCKS5 공용", "HTTP と SOCKS5 の共通ポート", "Dùng chung HTTP và SOCKS5", "مشترک برای HTTP و SOCKS5"}},
        {"断开连接后可修改端口", {"Disconnect to change the port", "中斷連線後可修改連接埠", "연결 해제 후 포트 변경", "切断後に変更できます", "Ngắt kết nối để đổi cổng", "برای تغییر درگاه، اتصال را قطع کنید"}},
        {"第三方客户端", {"3rd party", "第三方用戶端", "외부 앱", "非公式", "Bên thứ ba", "شخص ثالث"}},
        {"欢迎回来", {"Welcome back", "歡迎回來", "다시 오신 것을 환영합니다", "おかえりなさい", "Chào mừng trở lại", "خوش آمدید"}},
        {"登录账号", {"Sign in", "登入帳號", "로그인", "ログイン", "Đăng nhập", "ورود"}},
        {"重新登录", {"Sign in again", "重新登入", "다시 로그인", "再ログイン", "Đăng nhập lại", "ورود مجدد"}},
        {"退出登录", {"Sign out", "登出", "로그아웃", "ログアウト", "Đăng xuất", "خروج از حساب"}},
        {"登录", {"Sign in", "登入", "로그인", "ログイン", "Đăng nhập", "ورود"}},
        {"导入订阅", {"Import", "匯入訂閱", "구독 가져오기", "購読を追加", "Nhập đăng ký", "وارد کردن"}},
        {"返回客户端", {"Back to app", "返回用戶端", "앱으로 돌아가기", "アプリに戻る", "Về ứng dụng", "بازگشت به برنامه"}},
        {"返回登录", {"Back to sign in", "返回登入", "로그인으로", "ログインに戻る", "Về đăng nhập", "بازگشت به ورود"}},
        {"邮箱地址", {"Email", "電子郵件", "이메일", "メールアドレス", "Email", "ایمیل"}},
        {"请输入邮箱地址", {"Enter email", "請輸入電子郵件", "이메일 입력", "メールアドレスを入力", "Nhập email", "ایمیل را وارد کنید"}},
        {"密码", {"Password", "密碼", "비밀번호", "パスワード", "Mật khẩu", "گذرواژه"}},
        {"请输入密码", {"Enter password", "請輸入密碼", "비밀번호 입력", "パスワードを入力", "Nhập mật khẩu", "گذرواژه را وارد کنید"}},
        {"新密码", {"New password", "新密碼", "새 비밀번호", "新しいパスワード", "Mật khẩu mới", "گذرواژه جدید"}},
        {"设置新密码", {"Choose a password", "設定新密碼", "새 비밀번호 설정", "新しいパスワードを設定", "Đặt mật khẩu mới", "گذرواژه جدید را وارد کنید"}},
        {"注册账号", {"Sign up", "註冊帳號", "가입", "新規登録", "Đăng ký", "ثبت‌نام"}},
        {"注册猫猫云账号", {"Create an account", "註冊貓貓雲帳號", "계정 만들기", "アカウント作成", "Tạo tài khoản", "ساخت حساب"}},
        {"忘记密码？", {"Forgot password?", "忘記密碼？", "비밀번호 찾기", "パスワードをお忘れですか？", "Quên mật khẩu?", "فراموشی گذرواژه؟"}},
        {"重置密码", {"Reset password", "重設密碼", "비밀번호 재설정", "パスワード再設定", "Đặt lại mật khẩu", "بازنشانی گذرواژه"}},
        {"邮箱验证码", {"Email code", "電子郵件驗證碼", "이메일 인증 코드", "メール認証コード", "Mã xác minh", "کد ایمیل"}},
        {"发送验证码", {"Send code", "傳送驗證碼", "코드 전송", "コード送信", "Gửi mã", "ارسال کد"}},
        {"邀请码（选填）", {"Invite code (optional)", "邀請碼（選填）", "초대 코드 (선택)", "招待コード（任意）", "Mã mời (tùy chọn)", "کد دعوت (اختیاری)"}},
        {"请输入邀请码", {"Enter invite code", "請輸入邀請碼", "초대 코드 입력", "招待コードを入力", "Nhập mã mời", "کد دعوت را وارد کنید"}},
        {"登录会话仅保存在本机", {"Session saved only on this device", "登入工作階段只儲存於本機", "이 기기에만 로그인 세션 저장", "ログイン状態は端末にのみ保存", "Chỉ lưu phiên trên máy này", "نشست فقط در این دستگاه ذخیره می‌شود"}},
        {"当前 Windows 用户登录时启动 MaoLink", {"Start MaoLink when this Windows user signs in", "目前 Windows 使用者登入時啟動 MaoLink", "이 Windows 사용자가 로그인하면 MaoLink 시작", "この Windows ユーザーのログイン時に MaoLink を起動", "Mở MaoLink khi người dùng này đăng nhập Windows", "اجرای MaoLink هنگام ورود این کاربر ویندوز"}},
        {"打开节点选择", {"Browse nodes", "開啟節點選擇", "노드 목록 열기", "ノード一覧", "Danh sách máy chủ", "فهرست گره‌ها"}},
        {"配置与订阅", {"Profiles and subscriptions", "設定與訂閱", "설정 및 구독", "設定と購読", "Cấu hình và đăng ký", "پروفایل و اشتراک"}},
        {"更新当前配置", {"Update profile", "更新目前設定", "현재 설정 갱신", "現在の設定を更新", "Cập nhật cấu hình", "به‌روزرسانی پروفایل"}},
        {"关闭全部连接", {"Close all connections", "關閉所有連線", "모든 연결 닫기", "すべての接続を閉じる", "Đóng mọi kết nối", "بستن همه اتصال‌ها"}},
        {"开启终端代理", {"Enable terminal proxy", "啟用終端機代理", "터미널 프록시 켜기", "端末プロキシを有効化", "Bật proxy terminal", "فعال کردن پروکسی ترمینال"}},
        {"打开终端", {"Open terminal", "開啟終端機", "터미널 열기", "端末を開く", "Mở terminal", "باز کردن ترمینال"}},
        {"打开程序目录", {"Open app folder", "開啟程式目錄", "앱 폴더 열기", "アプリフォルダーを開く", "Mở thư mục ứng dụng", "پوشه برنامه"}},
        {"打开数据目录", {"Open data folder", "開啟資料目錄", "데이터 폴더 열기", "データフォルダーを開く", "Mở thư mục dữ liệu", "پوشه داده‌ها"}},
        {"重启内核", {"Restart core", "重新啟動核心", "코어 다시 시작", "コア再起動", "Khởi động lại lõi", "راه‌اندازی مجدد هسته"}},
        {"重启客户端", {"Restart app", "重新啟動程式", "앱 다시 시작", "アプリ再起動", "Khởi động lại", "راه‌اندازی مجدد برنامه"}},
        {"退出 MaoLink", {"Quit MaoLink", "結束 MaoLink", "MaoLink 종료", "MaoLink を終了", "Thoát MaoLink", "خروج از MaoLink"}},
        {"对比 HTTP / HTTPS 延迟", {"Compare HTTP / HTTPS latency", "比較 HTTP / HTTPS 延遲", "HTTP / HTTPS 지연 비교", "HTTP / HTTPS の遅延を比較", "So độ trễ HTTP / HTTPS", "مقایسه تأخیر HTTP و HTTPS"}},
        {"本次运行", {"This session", "本次執行", "현재 세션", "このセッション", "Phiên này", "نشست فعلی"}},
        {"清空日志", {"Clear logs", "清空記錄", "로그 지우기", "ログを消去", "Xóa nhật ký", "پاک کردن گزارش‌ها"}},
        {"关闭所选连接", {"Close selected", "關閉所選連線", "선택 연결 닫기", "選択した接続を閉じる", "Đóng kết nối đã chọn", "بستن مورد انتخابی"}},
        {"智能优选", {"Smart selection", "智慧優選", "스마트 선택", "スマート選択", "Chọn thông minh", "انتخاب هوشمند"}},
        {"订阅自动选择", {"Subscription auto-select", "訂閱自動選擇", "구독 자동 선택", "購読の自動選択", "Tự chọn theo đăng ký", "انتخاب خودکار اشتراک"}},
        {"恢复自动选择", {"Resume auto", "恢復自動選擇", "자동 선택 복원", "自動選択に戻す", "Khôi phục tự động", "بازگشت به خودکار"}},
        {"重新优选", {"Retry", "重新優選", "다시 선택", "再選択", "Chọn lại", "انتخاب مجدد"}},
        {"开启优选", {"Enable", "開啟優選", "활성화", "有効化", "Bật", "فعال کردن"}},
        {"关闭优选", {"Disable", "關閉優選", "비활성화", "無効化", "Tắt", "غیرفعال کردن"}},
        {"排除关键词", {"Exclude", "排除關鍵字", "제외할 단어", "除外語", "Loại trừ", "استثنا"}},
        {"输入地区或节点名称，用逗号、分号分隔", {"Regions or names, comma separated", "輸入地區或節點名稱，以逗號或分號分隔", "지역 또는 노드 이름을 쉼표로 구분", "地域とノード名をコンマで区切る", "Tên hoặc khu vực, cách bằng dấu phẩy", "منطقه یا نام‌ها با ویرگول انگلیسی"}},
        {"保存关键词", {"Save words", "儲存關鍵字", "저장", "保存", "Lưu", "ذخیره"}},
        {"搜索节点", {"Search nodes", "搜尋節點", "노드 검색", "ノード検索", "Tìm máy chủ", "جستجوی گره"}},
        {"原顺序", {"Original", "原順序", "원래 순서", "元の順序", "Thứ tự gốc", "ترتیب اصلی"}},
        {"按延迟", {"Latency", "按延遲", "지연 순", "遅延順", "Độ trễ", "تأخیر"}},
        {"全部测速", {"Test all", "全部測速", "전체 측정", "一括測定", "Đo tất cả", "آزمون همه"}},
        {"配置同步", {"Profile sync", "設定同步", "설정 동기화", "設定の同期", "Đồng bộ cấu hình", "همگام‌سازی پروفایل"}},
        {"当前订阅", {"Subscription", "目前訂閱", "현재 구독", "現在の購読", "Đăng ký hiện tại", "اشتراک فعلی"}},
        {"更新订阅", {"Update", "更新訂閱", "구독 갱신", "購読更新", "Cập nhật", "به‌روزرسانی"}},
        {"恢复账号配置", {"Restore profile", "還原帳號設定", "계정 설정 복원", "アカウント設定を復元", "Khôi phục", "بازیابی پروفایل"}},
        {"复制订阅地址", {"Copy URL", "複製訂閱網址", "주소 복사", "URL をコピー", "Chép URL", "کپی نشانی"}},
        {"使用订阅中的分组与规则", {"Subscription groups and rules", "使用訂閱中的群組與規則", "구독의 그룹 및 규칙", "購読のグループとルール", "Nhóm và quy tắc đăng ký", "گروه‌ها و قوانین اشتراک"}},
        {"切换为单组", {"Use one group", "切換為單群組", "단일 그룹 사용", "単一グループに変更", "Dùng một nhóm", "استفاده از یک گروه"}},
        {"恢复订阅规则", {"Restore rules", "還原訂閱規則", "구독 규칙 복원", "ルールを復元", "Khôi phục quy tắc", "بازیابی قوانین"}},
        {"配置诊断", {"Diagnostics", "設定診斷", "설정 진단", "設定診断", "Chẩn đoán", "عیب‌یابی"}},
        {"导出配置", {"Export", "匯出設定", "내보내기", "書き出し", "Xuất", "خروجی"}},
        {"查看节点", {"View nodes", "檢視節點", "노드 보기", "ノード一覧", "Máy chủ", "نمایش گره‌ها"}},
        {"查看预览", {"Preview", "檢視預覽", "미리 보기", "プレビュー", "Xem trước", "پیش‌نمایش"}},
        {"手动导入", {"Import", "手動匯入", "가져오기", "読み込み", "Nhập", "وارد کردن"}},
        {"手动导入配置", {"Manual import", "手動匯入設定", "수동 가져오기", "手動で読み込み", "Nhập thủ công", "ورود دستی"}},
        {"导入新订阅", {"Import subscription", "匯入新訂閱", "구독 추가", "新しい購読を追加", "Nhập đăng ký mới", "وارد کردن اشتراک"}},
        {"选择已导出的文件", {"Choose file", "選擇已匯出的檔案", "파일 선택", "ファイルを選択", "Chọn tệp", "انتخاب فایل"}},
        {"今天", {"Today", "今天", "오늘", "今日", "Hôm nay", "امروز"}},
        {"近 7 天", {"7 days", "近 7 天", "7일", "7 日", "7 ngày", "۷ روز"}},
        {"近 30 天", {"30 days", "近 30 天", "30일", "30 日", "30 ngày", "۳۰ روز"}},
        {"清空统计", {"Clear", "清空統計", "지우기", "統計消去", "Xóa", "پاک کردن"}},
        {"全部", {"All", "全部", "모두", "すべて", "Tất cả", "همه"}},
        {"代理", {"Proxy", "代理", "프록시", "プロキシ", "Proxy", "پروکسی"}},
        {"按域名", {"Domain", "依網域", "도메인", "ドメイン", "Tên miền", "دامنه"}},
        {"按进程", {"Process", "依程序", "프로세스", "プロセス", "Tiến trình", "پردازش"}},
        {"公告", {"News", "公告", "공지", "お知らせ", "Tin", "خبرها"}},
        {"套餐", {"Plans", "方案", "요금제", "プラン", "Gói", "طرح‌ها"}},
        {"订单", {"Orders", "訂單", "주문", "注文", "Đơn", "سفارش‌ها"}},
        {"邀请与佣金", {"Referrals", "邀請與佣金", "추천", "紹介", "Giới thiệu", "معرفی"}},
        {"保存更改", {"Save changes", "儲存變更", "변경 저장", "変更を保存", "Lưu thay đổi", "ذخیره تغییرات"}},
        {"编辑", {"Edit", "編輯", "편집", "編集", "Sửa", "ویرایش"}},
        {"完成", {"Done", "完成", "완료", "完了", "Xong", "انجام شد"}},
        {"添加", {"Add", "新增", "추가", "追加", "Thêm", "افزودن"}},
        {"添加规则", {"Add rule", "新增規則", "규칙 추가", "ルール追加", "Thêm quy tắc", "افزودن قانون"}},
        {"添加代理", {"Add proxy", "新增代理", "프록시 추가", "プロキシ追加", "Thêm proxy", "افزودن پروکسی"}},
        {"规则列表", {"Rules", "規則列表", "규칙 목록", "ルール一覧", "Quy tắc", "قوانین"}},
        {"落地代理列表", {"Exit proxies", "出口代理列表", "출구 프록시 목록", "出口プロキシ一覧", "Proxy đầu ra", "پروکسی‌های خروجی"}},
        {"SOCKS5 出口", {"SOCKS5 exit", "SOCKS5 出口", "SOCKS5 출구", "SOCKS5 出口", "Đầu ra SOCKS5", "خروجی SOCKS5"}},
        {"匹配顺序", {"Match order", "比對順序", "매칭 순서", "照合順序", "Thứ tự khớp", "ترتیب تطبیق"}},
    };
    // clang-format on
    return translations;
}

QString translate(const QString& source, bool* known = nullptr) {
    auto start = source.startsWith("●  ") ? 3 : 0;
    while (start < source.size() && source.at(start) == ' ')
        ++start;
    const auto pos = source.indexOf("     •     127.0.0.1:");
    const auto key = source.mid(start, pos < 0 ? -1 : pos - start);
    const auto it = dictionary().constFind(key);
    const bool found = it != dictionary().cend();
    if (known)
        *known = found;
    if (!found || !language)
        return source;
    return source.left(start) + QString::fromUtf8(it.value()[language - 1]) +
           (pos < 0 ? QString() : source.mid(pos));
}

// Only explicitly bound controls participate. Remember the displayed caption
// as well, so fresh status text on a reused control isn't overwritten.
void updateCaption(QObject* object) {
    auto* edit = qobject_cast<QLineEdit*>(object);
    auto* text = qobject_cast<QLabel*>(object);
    auto* button = qobject_cast<QAbstractButton*>(object);
    auto* action = qobject_cast<QAction*>(object);
    if (!edit && !text && !button && !action)
        return;
    const auto current = edit     ? edit->placeholderText()
                         : text   ? text->text()
                         : button ? button->text()
                                  : action->text();
    if (current.isEmpty())
        return;
    const QString source = current == object->property("shownCaption").toString()
                               ? object->property("sourceCaption").toString()
                               : current;
    bool known;
    auto result = translate(source, &known);
    if (!known)
        return;
    if (button || action)
        result.replace("&", "&&");
    object->setProperty("sourceCaption", source);
    object->setProperty("shownCaption", result);
    if (current == result)
        return;
    if (edit)
        edit->setPlaceholderText(result);
    else if (text) {
        if (text->toolTip() == current.toHtmlEscaped())
            text->setToolTip(result.toHtmlEscaped());
        text->setText(result);
    } else if (button)
        button->setText(result);
    else
        action->setText(result);
}

// Tray menus also contain arbitrary node names. Only bind submenu titles
// and actions carrying an explicit fixed source supplied by the tray.
void menuCaption(QMenu* menu, QAction* action) {
    const auto source = action->property("source").toString();
    if (!source.isEmpty())
        action->setText(caption(source));
    else if (menu->objectName() == "trayMenu" && action->menu())
        updateCaption(action);
}

class MenuCaptions final : public QObject {
  public:
    using QObject::QObject;
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::ActionAdded)
            if (auto* menu = qobject_cast<QMenu*>(object))
                menuCaption(menu, static_cast<QActionEvent*>(event)->action());
        if (event->type() == QEvent::Show) {
            if (auto* b = qobject_cast<QPushButton*>(object);
                b && (b->property("role") == "serviceTab" || b->objectName() == "terminalToggle" ||
                      b->objectName() == "copyTerminal"))
                updateCaption(b);
        }
        return false;
    }
};

void updateHelp(QWidget* control, const QString& title, const QString& description) {
    const auto heading = caption(title);
    control->setAccessibleName(heading + " · " + caption("帮助"));
    control->setAccessibleDescription(description);
    QString tip = "<b>" + heading.toHtmlEscaped() + "</b>";
    for (const auto& line : description.split('\n'))
        tip += "<p style='margin-top:5px; margin-bottom:0'>" + line.toHtmlEscaped() + "</p>";
    control->setToolTip(tip);
}

void refreshCaptions() {
    for (auto* w : QApplication::allWidgets()) {
        if (const auto tip = w->property("sidebarTip").toString(); !tip.isEmpty()) {
            w->setToolTip(caption(tip));
            w->setAccessibleName(caption(tip));
        }
        if (const auto title = w->property("settingsTitle").toString(); !title.isEmpty()) {
            w->setAccessibleName(caption(title));
            w->setAccessibleDescription(caption(w->property("settingsHint").toString()));
        }
        if (w->property("sourceCaption").isValid())
            updateCaption(w);
        if (const auto title = w->property("helpTitle").toString(); !title.isEmpty())
            updateHelp(w, title, helpText(title, language));
        if (auto* menu = qobject_cast<QMenu*>(w))
            for (auto* action : menu->actions())
                menuCaption(menu, action);
        if (auto* combo = qobject_cast<QComboBox*>(w)) {
            if (combo->objectName() == "themeAccent") {
                QSignalBlocker block(combo);
                combo->setAccessibleName(caption("主题色"));
                for (int i = 0; i < int(std::size(accents)); ++i)
                    combo->setItemText(i, caption(accents[i].name));
                combo->setCurrentIndex(accent);
            } else if (combo->objectName() == "themeSource") {
                QSignalBlocker block(combo);
                combo->setAccessibleName(caption("自动切换"));
                combo->setItemText(0, caption("跟随系统"));
                combo->setItemText(1, caption("按时间切换"));
            } else if (combo->objectName() == "languageChoice") {
                QSignalBlocker block(combo);
                combo->setAccessibleName(caption("语言"));
                combo->setCurrentIndex(combo->findData(languages[language].code));
            }
        }
    }
}

bool savePreferences() {
    if (!saveToDisk)
        return true;
    try {
        QSettings settings(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
        settings.setValue("accent", accentHex());
        settings.setValue("language", QString::fromUtf8(languages[language].code));
        settings.sync();
        return settings.status() == QSettings::NoError;
    } catch (...) {
        return false;
    }
}

QIcon swatch(const QColor& color) {
    QPixmap pix(48, 48);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(3, 3, 42, 42);
    p.end();
    return QIcon(pix);
}
} // namespace

QString accentHex() {
    return QString::fromLatin1(accents[accent].code);
}

QString caption(const QString& source) {
    return translate(source);
}

void bindCaption(QWidget* widget) {
    updateCaption(widget);
}

QPushButton* titleHelp(const QString& title) {
    const auto description = helpText(title, language);
    if (description.isEmpty())
        return nullptr;
    auto* help = button("", {}, "help", "CircleHelp", "titleHelp");
    help->setFixedSize(20, 20);
    help->setProperty("helpTitle", title);
    help->setToolTipDuration(15000);
    updateHelp(help, title, description);
    // Native hover also works when the adjacent setting is disabled.
    // Clicking or pressing Space shows the same explanation immediately.
    QObject::connect(help, &QPushButton::clicked, help, [help] {
        QToolTip::showText(help->mapToGlobal(help->rect().bottomLeft()), help->toolTip(), help, help->rect(),
                           help->toolTipDuration());
    });
    return help;
}

void loadPreferences(bool persist) {
    static QPointer<MenuCaptions> filter;
    if (!filter) {
        filter = new MenuCaptions(qApp);
        qApp->installEventFilter(filter);
    }
    saveToDisk = persist;
    const int previousAccent = accent, previousLanguage = language;
    accent = language = 0;
    if (saveToDisk) {
        try {
            QSettings settings(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
            language = indexOf(languages, settings.value("language").toString());
            accent = indexOf(accents, settings.value("accent").toString().toLower());
        } catch (...) {
            accent = language = 0;
        }
    }
    if (accent != previousAccent)
        applyTheme(darkMode() ? "dark" : "light");
    if (language != previousLanguage || accent != previousAccent)
        refreshCaptions();
}

QWidget* preferenceControls() {
    auto* panel = new QWidget;
    auto* body = column(panel, 11);
    auto add = [body](QString iconName, QString title, QString hint, QString id) {
        auto* layout = row();
        body->addLayout(layout);
        layout->addWidget(titleBlock(iconName, title, hint), 1);
        auto* combo = new QComboBox;
        combo->setObjectName(id);
        combo->setAccessibleName(caption(title));
        combo->setFixedWidth(178);
        layout->addWidget(combo);
        return combo;
    };
    auto* colors = add("Sparkles", "主题色", {}, "themeAccent");
    for (const auto& choice : accents)
        colors->addItem(swatch(QColor(choice.code)), caption(choice.name), choice.code);
    colors->setMaxVisibleItems(int(std::size(accents)));
    colors->setCurrentIndex(accent);
    body->addWidget(rule());
    auto* locale = add("Earth", "语言", scope, "languageChoice");
    for (int i : {1, 0, 2, 3, 4, 5, 6})
        locale->addItem(languages[i].name, languages[i].code);
    locale->setCurrentIndex(locale->findData(languages[language].code));
    auto* warning = label("", "warning", true);
    warning->hide();
    body->addWidget(warning);
    auto save = [warning] {
        const bool ok = savePreferences();
        warning->setVisible(!ok);
        if (!ok)
            warning->setText(caption("偏好未能保存，仅本次有效。"));
    };
    QObject::connect(colors, &QComboBox::currentIndexChanged, panel, [=](int) {
        accent = indexOf(accents, colors->currentData().toString());
        applyTheme(darkMode() ? "dark" : "light");
        save();
    });
    QObject::connect(locale, &QComboBox::currentIndexChanged, panel, [=](int) {
        language = indexOf(languages, locale->currentData().toString());
        refreshCaptions();
        save();
    });
    return panel;
}
} // namespace ui
