// AetherGuard — a private, local-first password manager.
//
// Modern C++ (Qt 6.12 / QML), Wayland-native on Linux, single encrypted
// vault file, and a built-in peer-to-peer sync engine (VaultSyncEngine)
// for device-to-device sync of the encrypted file via LAN discovery,
// Syncthing's public global-discovery servers, and Syncthing relays —
// all inside this process, no external sync binary. No telemetry, no
// accounts; network traffic is only ever to paired devices (directly,
// or ciphertext-only through relays).

#include "VaultSyncEngine.h"
#include "VaultManager.h"

#include <cstdio>

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QGuiApplication>
// The tray (QWidget menu + QSystemTrayIcon) is desktop-only: Android has
// no tray/status-notifier concept and must stay on QGuiApplication.
#if defined(AETHERGUARD_HAS_TRAY) && !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
#define AETHERGUARD_TRAY 1
#include <QApplication>
#endif
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickWindow>
#include <QSettings>
#include <QSslSocket>
#include <QTimer>
#include <QStandardPaths>

#ifdef AETHERGUARD_TRAY
#include <QAction>
#include <QMenu>
#include <QSystemTrayIcon>
#endif

#if defined(Q_OS_UNIX)
#include <sys/resource.h>
#include <unistd.h>
#endif

using namespace ag;

namespace {

void disableCoreDumps()
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_ANDROID)
    // Secrets must never end up in a crash dump. (Android's sandbox
    // crash handling does not use RLIMIT_CORE the same way, so skip it.)
    const struct rlimit noCore{0, 0};
    setrlimit(RLIMIT_CORE, &noCore);
#endif
}

} // namespace

namespace {
// Debug logging for the smoke/QA build only; compiled out in release.
#ifdef AETHERGUARD_SMOKE
void dbg(const char *msg)
{
    fprintf(stderr, "%s\n", msg);
    fflush(stderr);
}
#else
inline void dbg(const char *) {}
#endif
} // namespace

int main(int argc, char *argv[])
{
    disableCoreDumps();

#ifdef AETHERGUARD_TRAY
    // The tray context menu (QMenu) is a QWidget, so the app must be a
    // QApplication when tray support is compiled in. Without Widgets the
    // lighter QGuiApplication is used.
    QApplication app(argc, argv);
#else
    QGuiApplication app(argc, argv);
#endif
    QGuiApplication::setOrganizationName(QStringLiteral("AetherGuard"));
    QGuiApplication::setOrganizationDomain(QStringLiteral("aetherguard.local"));
    QGuiApplication::setApplicationName(QStringLiteral("AetherGuard"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("AetherGuard"));
    QGuiApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    // Window/taskbar icon for every top-level window (the exe file icon
    // alone doesn't always surface in the taskbar while running).
    QGuiApplication::setWindowIcon(
        QIcon(QStringLiteral(":/qt/qml/AetherGuard/assets/aetherguard.svg")));
#if !defined(Q_OS_ANDROID)
    // Desktop: closing the window may just hide to tray. On Android the
    // single activity owns the lifecycle; never suppress quit there.
    QGuiApplication::setQuitOnLastWindowClosed(false);
#endif

    // Force the OpenSSL TLS backend before any QSslSocket/QNAM use: the
    // default Schannel backend on Windows has weak/no client-certificate
    // support via QSslConfiguration, which breaks global-discovery
    // announces (server replies 403 "no certificate presented") and
    // peer certificate pinning. No-op where OpenSSL is unavailable.
    if (QSslSocket::availableBackends().contains(QStringLiteral("openssl")))
        QSslSocket::setActiveBackend(QStringLiteral("openssl"));

    // Wayland: Qt picks the wayland platform plugin automatically when
    // WAYLAND_DISPLAY is set (honours QT_QPA_PLATFORM overrides). Nothing
    // X11-specific is used anywhere — no global hotkeys, no synthetic
    // key input (auto-type); see README "Wayland notes".

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("AetherGuard — private local-first password manager"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption openVaultOption(
        QStringLiteral("open"), QStringLiteral("Open this vault file"), QStringLiteral("path"));
    QCommandLineOption noSyncOption(
        QStringList{QStringLiteral("no-sync"), QStringLiteral("no-syncthing")},
        QStringLiteral("Do not start the built-in sync engine"));
    parser.addOption(openVaultOption);
    parser.addOption(noSyncOption);
    parser.addPositionalArgument(QStringLiteral("vault"),
                                 QStringLiteral("Vault file to open"));
#if !defined(Q_OS_ANDROID)
    // Android launches have no desktop argv to parse (the activity
    // intent may carry data, but vaults are picked in-app via SAF).
    parser.process(app);
#endif

#if !defined(Q_OS_ANDROID)
    // Single instance: a second launch would race the same vault file.
    // (Android allows only one activity instance for this app, and a
    // lock file left in the sandbox cache could wedge future launches.)
    QString lockDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (lockDir.isEmpty()) // RuntimeLocation is unsupported on Windows
        lockDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (lockDir.isEmpty())
        lockDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString lockPath = lockDir + QStringLiteral("/aetherguard.lock");
    QLockFile singleInstance(lockPath);
    // Default stale time (30 s): a crashed instance's lock expires instead
    // of wedging every future launch. Never set this to 0.
    if (!singleInstance.tryLock(100)) {
        if (singleInstance.error() == QLockFile::LockFailedError) {
            qWarning("AetherGuard is already running.");
            return 0;
        }
        // Lock file could not even be created (permissions etc.): starting
        // anyway is better than refusing to launch the password manager.
        qWarning("Could not create single-instance lock (%s); continuing.",
                 qPrintable(lockPath));
    }
#endif

    VaultManager vault;
    VaultSyncEngine syncEngine;

    QQmlApplicationEngine engine;
    // Deployed layouts (windeployqt / linuxdeploy) put QML modules in a
    // "qml" folder next to the executable which is not always listed in
    // qt.conf's QmlImports; add it explicitly when present. (Android
    // bundles QML in resources inside the APK — no such folder exists.)
#if !defined(Q_OS_ANDROID)
    engine.addImportPath(QCoreApplication::applicationDirPath() + QStringLiteral("/qml"));
#endif
    engine.rootContext()->setContextProperty(QStringLiteral("vaultManager"), &vault);
    engine.rootContext()->setContextProperty(QStringLiteral("syncManager"),
                                             &syncEngine);

    const auto initialVault = parser.isSet(openVaultOption)
                                  ? parser.value(openVaultOption)
                                  : (parser.positionalArguments().isEmpty()
                                         ? QString()
                                         : parser.positionalArguments().first());
    engine.rootContext()->setContextProperty(QStringLiteral("initialVaultPath"),
                                             initialVault);
#ifdef AETHERGUARD_TRAY
    engine.rootContext()->setContextProperty(QStringLiteral("trayAvailable"), true);
#else
    engine.rootContext()->setContextProperty(QStringLiteral("trayAvailable"), false);
#endif

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     []() {
                         dbg("CHECKPOINT objectCreationFailed");
                         QCoreApplication::exit(1);
                     },
                     Qt::QueuedConnection);
    QObject::connect(&engine, &QQmlEngine::warnings, [](const QList<QQmlError> &warnings) {
        for (const QQmlError &e : warnings) {
            char buf[1024];
            snprintf(buf, sizeof(buf), "QMLERR %s", qPrintable(e.toString()));
            dbg(buf);
        }
    });
    engine.loadFromModule(QStringLiteral("AetherGuard"), QStringLiteral("Main"));

#ifdef AETHERGUARD_TRAY
    QSystemTrayIcon tray;
    tray.setIcon(QIcon(QStringLiteral(":/qt/qml/AetherGuard/assets/aetherguard.svg")));
    tray.setToolTip(QStringLiteral("AetherGuard"));
    QMenu trayMenu;
    QAction *openAction = trayMenu.addAction(QObject::tr("Open AetherGuard"));
    QAction *lockAction = trayMenu.addAction(QObject::tr("Lock vault"));
    QAction *quitAction = trayMenu.addAction(QObject::tr("Quit"));
    tray.setContextMenu(&trayMenu);
    QObject::connect(openAction, &QAction::triggered, [&] {
        for (QWindow *w : app.allWindows()) {
            w->show();
            w->raise();
            w->requestActivate();
        }
    });
    QObject::connect(lockAction, &QAction::triggered, [&vault] { vault.lock(); });
    QObject::connect(quitAction, &QAction::triggered, &app, &QGuiApplication::quit);
    QObject::connect(&tray, &QSystemTrayIcon::activated, [&](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            for (QWindow *w : app.allWindows()) {
                if (w->isVisible())
                    w->hide();
                else {
                    w->show();
                    w->raise();
                    w->requestActivate();
                }
            }
        }
    });
    tray.show(); // no-op on desktops without a StatusNotifier host
#endif

    // Vault <-> sync engine wiring.
    QObject::connect(&vault, &VaultManager::vaultPathChanged, [&] {
        if (!vault.vaultPath().isEmpty()) {
            const QString dir =
                QFileInfo(vault.vaultPath()).absolutePath();
            syncEngine.setVaultPath(vault.vaultPath());
        }
    });
    QObject::connect(&vault, &VaultManager::vaultSaved, [&syncEngine](const QString &) {
        syncEngine.connectNow();
    });
    if (!vault.vaultPath().isEmpty())
        syncEngine.setVaultPath(vault.vaultPath());

    // Start the built-in sync engine (in-process; no daemon to spawn).
    if (syncEngine.syncEnabled() && !parser.isSet(noSyncOption))
        syncEngine.startEngine();

#if defined(AETHERGUARD_SMOKE) && !defined(Q_OS_ANDROID)
    // QA-only driver (compile with -DAETHERGUARD_SMOKE=ON): screenshots the
    // lock and vault screens offscreen. Enable via env AETHERGUARD_SMOKE_DIR.
    if (qEnvironmentVariableIsSet("AETHERGUARD_SMOKE_DIR")) {
        const QString smokeDir = qEnvironmentVariable("AETHERGUARD_SMOKE_DIR");
        const QString smokeVault = smokeDir + QStringLiteral("/smoke.agvault");
        QFile::remove(smokeVault);
        QQuickWindow *win = nullptr;
        for (QObject *o : engine.rootObjects())
            if ((win = qobject_cast<QQuickWindow *>(o)))
                break;
        auto grab = [&win, &app](const QString &file) {
            QTimer::singleShot(800, &app, [win, file] {
                if (win) {
                    const QImage img = win->grabWindow();
                    img.save(file);
                }
            });
        };
        if (win)
            grab(smokeDir + QStringLiteral("/lock.png"));
        QTimer::singleShot(1800, &app, [&vault, smokeVault] {
            vault.createVault(smokeVault,
                              QStringLiteral("correct horse battery staple"));
        });
        QTimer::singleShot(12000, &app, [&vault, &app, grab, smokeDir] {
            if (!vault.unlocked()) {
                qWarning("smoke: vault did not unlock");
                app.exit(3);
                return;
            }
            vault.addEntry({{QStringLiteral("title"), QStringLiteral("GitHub")},
                            {QStringLiteral("username"), QStringLiteral("arnab@example.com")},
                            {QStringLiteral("password"), QStringLiteral("Tr7$kQ9!mZ2#vL8p")},
                            {QStringLiteral("url"), QStringLiteral("https://github.com")},
                            {QStringLiteral("notes"), QStringLiteral("Main account")},
                            {QStringLiteral("totpSecret"), QStringLiteral("JBSWY3DPEHPK3PXP")},
                            {QStringLiteral("favorite"), true},
                            {QStringLiteral("tags"), QStringLiteral("dev, important")}});
            vault.addEntry({{QStringLiteral("title"), QStringLiteral("Bank")},
                            {QStringLiteral("username"), QStringLiteral("arnab.das")},
                            {QStringLiteral("password"), QStringLiteral("9fK2!xQw")},
                            {QStringLiteral("url"), QStringLiteral("https://bank.example.com")}});
            vault.flushSave();
            grab(smokeDir + QStringLiteral("/vault.png"));
            QTimer::singleShot(2000, &app, [&app] { app.quit(); });
        });
        QTimer::singleShot(60000, &app, [&app] { app.exit(4); });
    }
#endif

    const int rc = app.exec();

    vault.flushSave();
    syncEngine.stopEngine();
    return rc;
}
