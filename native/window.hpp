#pragma once
#include "widgets.hpp"
#include "platform.hpp"
#include "account.hpp"
#include "account_provider.hpp"
#include "subscriptions.hpp"
#include "engine.hpp"
#include "services.hpp"
#include "traffic.hpp"
#include "policy.hpp"
#include <QtConcurrent/QtConcurrentRun>
#include <optional>

class Window final : public QWidget {
  public:
    explicit Window(account::Transport transport = {}, bool loginLaunch = false);
    ~Window() override;
    void activate();

  private:
    using Json = mx::Json;
    using Done = std::function<void()>;
    using Work = std::function<Done()>;
    using Failure = std::function<void(QString)>;
    enum Page {
        Login,
        Import,
        Register,
        Reset,
        Home,
        Nodes,
        Profile,
        Logs,
        Settings,
        Connections,
        CustomRules,
        Landing,
        Traffic,
        Devices,
        Service,
        NetworkTools,
        Advanced
    };
    Page page = Login;
    account::Transport network;
    ml::Engine engine;
    account::Result data;
    QString base, email, subscription, mode = "rule", route = "system", groupName, choice, filter;
    QStringList names, terms, logs;
    ml::RuntimeOptions runtime;
    bool guardPending = false;
    bool developerOptions = false;
    bool useConcord = false;
    void setDevelopment(bool enabled, bool concord);
    QString effectiveMode() const { return runtime.allowDirectFallback ? mode : QStringLiteral("global"); }
    void reconcileGuard();
    bool guardConfirmed = false;
    bool guardWarningQueued = false;
    void warnPendingGuard();
    void recordGuard(std::optional<bool> verified, bool requested = false);
    ml::CoreImage chosenCore() const;
    QString coreName() const;
    void advanced(QVBoxLayout* body);
    void loadRuntime();
    bool storeRuntime(const ml::RuntimeOptions& next);
    void logPage(QVBoxLayout* body);
    void refreshLogs();
    QByteArray diagnostics() const;
    QPointer<QPlainTextEdit> logView;
    QPointer<QComboBox> logFilter;
    QHash<QString, QPointer<QLabel>> delayLabels;
    Json healthCache = Json::object(), healthNodes = Json::object(), endpoints = Json::object();
    QThreadPool healthWrites;
    QElapsedTimer linkPoll, linkSettling, healthUpdated;
    QString healthLink, healthPath;
    bool healthLoaded = false, healthBlocked = false, reconfirm = false;
    int smartLevel = 1;
    void pollLink(bool force = false);
    void refreshHealth(const QStringList& measured = {});
    void persistHealth();
    void showHealth(const QString& node);
    int stability(const QString& node) const;
    QTimer sortRefresh;
    void updateDelayLabel(const QString& name);
    QString appearance = "auto";
    ui::ThemeSchedule themeSchedule;
    QTimer themeTimer;
    void initTheme();
    void refreshTheme(QTime now = QTime::currentTime());
    void saveTheme();
    bool unifiedDelay = true;
    int probeLimit = 3;
    void pickAppearance(const QString& name);
    void selectMode(const QString& value);
    Json policy = ml::normalizePolicy({});
    ui::Traffic traffic;
    QPointer<QWidget> landingPanel, rulePanel;
    struct NetworkDraft {
        bool ipv6, dns;
        QString servers, nodes;
    };
    std::optional<NetworkDraft> networkDraft;
    std::optional<int> portDraft;
    QString settingsAnchor;
    bool hasEdits() const;
    bool terminalEnabled = false;
    int terminalShell = 0;
    QString closeBehavior = "tray";
    bool lightweight = false, autoLight = false, relaunch = false;
    QTimer idleLight;
    void setupTray(QMenu* menu);
    void installTray();
    void openAtStartup();
    static unsigned int activationMessage();
    void refreshTray();
    void trayRoute(QString target);
    void restartCore();
    void toggleLight();
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void startOnLogin(QVBoxLayout*);
    bool resumeOnCrash = false, stopping = false;
    const bool loginLaunch;
    bool quietLogin, connectOnLogin = true, allowLoginTun = false;
    Json lastConnection = Json::object(), interrupted;
    Json connectionSnapshot(const std::string& type, bool dynamic) const;
    void rememberConnection();
    bool retryLoginSync();
    void cancelStartupRecovery();
    void finishQuietLogin();
    QTimer loginRetry;
    int loginAttempts = 0;
    void beginStartup(bool restoredProxy);
    bool recoverConnection();
    void clearSession();
    bool startupMock = false;
    bool glass = true;
    QWidget* rim = nullptr;
    void paintEvent(QPaintEvent*) override;
    void updateGlass();
    void coreControls(QVBoxLayout*);
    void checkUpdate(bool manual);
    void refreshUpdate();
    void loadUpdates();
    void rollbackCore(bool failed);
    ml::CoreImage installed;
    QString activeCore, coreStatus;
    bool autoUpgrade = false, checking = false;
    QTimer updateTimer, progressTimer;
    ml::download::Progress upgradeProgress;
    qint64 lastCheck = 0;
    bool wantsRelaunch() const { return relaunch; }
    friend int main(int, char**);
    friend struct WindowsRegressionChecks;
    friend struct SubscriptionLibrary;
    bool discardEdits();
    void navigate(Page next);
    void aboutOptions(QVBoxLayout* body);
    static QString settingsTitle(Page page);
    void proxySettings(QVBoxLayout* body);
    void savePolicy(Json value, bool landing);
    void testLanding();
    bool terminalProxyReady() const {
        return runtime.allowDirectFallback || (connected() && guardConfirmed && engine.running());
    }
    void launchTerminal(int shell);
    QMap<QString, QString> types;
    QMap<QString, int> delays;
    std::vector<ml::Group> groups;
    bool accountSource = false, autoOn = false, simple = false;
    bool busy = false, ending = false, quitting = false, running = false, sampling = false;
    int sort = 0;
    int port = 10090;
    qint64 connectedAt = 0, updated = 0;
    ml::Stats stats;
    QList<ui::Chart::Sample> history;
    QTimer pulse, repeat, notification;
    QString information, autoInfo, routingError;
    QThreadPool workers, probes;
    int generation = 0, remaining = 0;
    bool optimizing = false, explicitChoice = false;
    bool selectionExpired = false;
    QWidget *content = nullptr, *caption = nullptr;
    QSystemTrayIcon* tray = nullptr;
    QLabel* toast = nullptr;
    QPointer<QLabel> timeView, upView, downView, totalView;
    QPointer<ui::Chart> graph;
    QPointer<QWidget> gridArea;
    QPointer<QPushButton> pingButton;
    QPointer<QLineEdit> keys;
    QPointer<QLabel> autoLabel;
    QString selected() const;
    QStringList displayed() const;
    QStringList candidates(const QStringList& exclusions) const;
    std::set<std::string> excludedNames(const QStringList& keywords) const;
    const ml::Group* urlTest(const QString& name) const;
    void resumeUrlTest();
    QString profilePath() const;
    bool loggedIn() const { return !data.token.empty(); }
    bool accountActive() const { return loggedIn() && accountSource; }
    bool hasSubscription() const { return ready() || loggedIn() || !subscriptions.empty(); }
    ml::AccountCapabilities accountFeatures() const {
        return accountActive() ? ml::maomaoyun().capabilities() : ml::AccountCapabilities{};
    }
    QString subscriptionTitle() const;
    bool ready() const { return data.files.count > 0; }
    bool connected() const { return connectedAt > 0; }
    static bool canDrag(QWidget* target);
    bool sidebarCollapsed = false;
    enum HomeModule {
        HomeModes=1, HomeStats=2, HomeChart=4, HomeQuota=8, HomeTools=16, HomeFlows=32,
        DefaultHome=HomeModes | HomeStats | HomeChart | HomeQuota | HomeTools
    };
    int homeModules = DefaultHome;
    void customizeHome();
    int sidebarWidth() const { return sidebarCollapsed ? 70 : 178; }
    int nodeColumns(int width) const { return width - sidebarWidth() >= 742 ? 3 : 2; }
    void fitWorkArea();
    void resizeEvent(QResizeEvent*) override;
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;
    bool eventFilter(QObject*, QEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void leave();
    enum class Level { Debug, Info, Warning, Error };
    void log(QString message, Level level = Level::Info);
    void notify(QString message);
    void task(Work work, Failure failure = {}, bool exclusive = true, QThreadPool* queue = nullptr);
    void render(Page next);
    void loginPage();
    void importer(QVBoxLayout*);
    void shell();
    void home(QVBoxLayout*, QWidget* viewport);
    void nodes(QVBoxLayout*);
    void drawGrid();
    QStringList gridNodes() const;
    void reorderGrid();
    void profile(QVBoxLayout*);
    void routingControls(QVBoxLayout*);
    void toggleRouting();
    int settingsOffset = 0, settingsSection = 0;
    void settings(QVBoxLayout* body, QVBoxLayout* header, QScrollArea* scroll);
    void appearanceOptions(QVBoxLayout* body);
    void behaviorOptions(QVBoxLayout* body);
    void applicationOptions(QVBoxLayout* body);
    void metrics();
    void tick();
    bool profileBlocked = false;
    bool loadProfile();
    bool save(const Json* newPolicy = nullptr);
    Json profileState() const;
    void restoreProfile(const Json& state);
    void indexNodes();
    void refreshRoutingChoices();
    void accept(account::Result result, bool account, QString url = {}, QString loginBase = {},
                QString loginEmail = {}, bool fromCache = false);
    void applyAccount(account::Result result, QString loginBase, QString loginEmail, bool fromCache);
    void sync(bool startup = false);
    bool usageRefreshPaused() const { return guardPending && !connected(); }
    void refreshUsage(bool manual);
    QWidget* accountPlan();
    qint64 nextUsage = 0;
    bool usagePending = false;
    bool hasAutoGroup() const;
    void probeOverview();
    QString liveNode, measuredNode;
    QPointer<QLabel> overviewDelay;
    QElapsedTimer measuredAt;
    bool overviewProbing = false;
    int measuredMs = 0;
    QList<ml::Subscription> subscriptions;
    ml::Subscription cachedAccount;
    QString testProfilePath;
    void openCachedAccount();
    int activeSubscription = -1;
    qint64 nextSubscriptionCheck = 0;
    bool subscriptionRefreshPending = false;
    void importData(QString text, QString file = {}, QString name = {}, int replace = -1);
    bool accountExpanded = false;
    void subscriptionDetails(QVBoxLayout* body);
    void pasteSubscription();
    void chooseSubscriptionFile(const QString& name = {});
    void rememberSubscription();
    void restoreSubscriptions(const Json& state);
    bool applySubscription(QList<ml::Subscription> next, int index, account::Result result, bool same, bool warm);
    bool saveSubscriptions(QList<ml::Subscription> next, int current);
    void updateSubscription(int index, bool automatic = false);
    void fetchSubscription(ml::Subscription item, QString text, int index, bool activate, bool automatic);
    void switchSubscription(int index, bool removePrevious = false);
    void deleteSubscription(int index);
    void refreshDueSubscription();
    void exportFile(int which);
    void logout();
    bool prepareConnection(Done after, bool confirmedTun, bool restoring);
    void launch(bool connectNow, Done after = {}, bool confirmedTun = false, Json recovery = {});
    enum class StopReason { Disconnect, Restart, Failure };
    void disconnectCore(Done after = {}, StopReason reason = StopReason::Disconnect);
    void selectNode(QString node, bool automatic = false);
    void setAuto(bool enabled, QString text, bool run);
    void compareDelay(const QString& node);
    void measure(bool automatic);
    void cancelMeasure();
    void nextProbe(std::shared_ptr<QStringList> queue, int id);
    ServiceCall serviceCall();
};
