#include "PlatformFiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>

#if defined(Q_OS_ANDROID)
#include <QJniObject>
#endif

namespace ag::platform {
namespace {

QString failMsg(QString *error, const QString &msg)
{
    if (error)
        *error = msg;
    return QString();
}

bool readLocalFile(const QString &path, QByteArray &out, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Could not open file");
        return false;
    }
    out = f.readAll();
    return f.error() == QFileDevice::NoError;
}

bool writeLocalFile(const QString &path, const QByteArray &data, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const bool ok = f.write(data) == data.size();
    f.close();
    if (!ok && error)
        *error = QStringLiteral("Could not write file");
    return ok && f.error() == QFileDevice::NoError;
}

// Only used by the Android content:// paths below.
#if defined(Q_OS_ANDROID)
QString sanitizeFileName(QString name)
{
    name = name.trimmed();
    for (const QChar c : QStringLiteral("/\\:*?\"<>|"))
        name.replace(c, QLatin1Char('_'));
    while (name.startsWith(QLatin1Char('.')))
        name.remove(0, 1);
    return name.isEmpty() ? QStringLiteral("imported-file") : name;
}

// Where Android picker imports land: the shared vault folder when
// All Files Access is granted (so external sync tools can reach them),
// otherwise app-private storage.
QString importsDir()
{
    if (hasAllFilesAccess()) {
        const QString docs = QStandardPaths::writableLocation(
            QStandardPaths::DocumentsLocation);
        if (!docs.isEmpty()) {
            const QString dir = docs + QStringLiteral("/AetherGuardSync");
            QDir().mkpath(dir);
            return dir;
        }
    }
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    dir += QStringLiteral("/imports");
    QDir().mkpath(dir);
    return dir;
}
#endif // Q_OS_ANDROID

#if defined(Q_OS_ANDROID)
// Calls org.aetherguard.AndroidFiles.<method>(activity, ...) via JNI.
// The Java side catches every exception and reports failure by return
// value, so no JNI exception is ever left pending.
QJniObject androidActivity()
{
    return QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNativeInterface", "activity",
        "()Landroid/app/Activity;");
}

bool javaCopyUriToFile(const QUrl &url, const QString &destPath)
{
    const QJniObject activity = androidActivity();
    if (!activity.isValid())
        return false;
    const QJniObject uriStr = QJniObject::fromString(url.toString());
    const QJniObject destStr = QJniObject::fromString(destPath);
    return QJniObject::callStaticMethod<jboolean>(
        "org/aetherguard/AndroidFiles", "copyUriToFile",
        "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Z",
        activity.object(), uriStr.object(), destStr.object());
}

bool javaCopyFileToUri(const QString &srcPath, const QUrl &url)
{
    const QJniObject activity = androidActivity();
    if (!activity.isValid())
        return false;
    const QJniObject srcStr = QJniObject::fromString(srcPath);
    const QJniObject uriStr = QJniObject::fromString(url.toString());
    return QJniObject::callStaticMethod<jboolean>(
        "org/aetherguard/AndroidFiles", "copyFileToUri",
        "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Z",
        activity.object(), srcStr.object(), uriStr.object());
}

QString javaDisplayName(const QUrl &url)
{
    const QJniObject activity = androidActivity();
    if (!activity.isValid())
        return {};
    const QJniObject uriStr = QJniObject::fromString(url.toString());
    const QJniObject name = QJniObject::callStaticObjectMethod(
        "org/aetherguard/AndroidFiles", "displayName",
        "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;",
        activity.object(), uriStr.object());
    return name.isValid() ? name.toString() : QString();
}
#endif

} // namespace

bool readFileFromUrl(const QUrl &url, QByteArray &out, QString *error)
{
    out.clear();
    if (url.isLocalFile())
        return readLocalFile(url.toLocalFile(), out, error);
#if defined(Q_OS_ANDROID)
    if (url.scheme() == QStringLiteral("content")) {
        const QString tmp = importsDir() + QStringLiteral("/read-")
                            + QUuid::createUuid().toString(QUuid::WithoutBraces)
                            + QStringLiteral(".tmp");
        if (!javaCopyUriToFile(url, tmp)) {
            QFile::remove(tmp);
            failMsg(error, QStringLiteral("Could not read the selected file"));
            return false;
        }
        const bool ok = readLocalFile(tmp, out, error);
        QFile::remove(tmp);
        return ok;
    }
#else
    (void)error;
#endif
    failMsg(error, QStringLiteral("Unsupported file location"));
    return false;
}

bool writeFileToUrl(const QUrl &url, const QByteArray &data, QString *error)
{
    if (url.isLocalFile())
        return writeLocalFile(url.toLocalFile(), data, error);
#if defined(Q_OS_ANDROID)
    if (url.scheme() == QStringLiteral("content")) {
        const QString tmp = importsDir() + QStringLiteral("/write-")
                            + QUuid::createUuid().toString(QUuid::WithoutBraces)
                            + QStringLiteral(".tmp");
        if (!writeLocalFile(tmp, data, error))
            return false;
        const bool ok = javaCopyFileToUri(tmp, url);
        QFile::remove(tmp);
        if (!ok)
            failMsg(error, QStringLiteral("Could not write the selected file"));
        return ok;
    }
#endif
    failMsg(error, QStringLiteral("Unsupported file location"));
    return false;
}

QString displayNameForUrl(const QUrl &url)
{
#if defined(Q_OS_ANDROID)
    if (url.scheme() == QStringLiteral("content")) {
        const QString name = javaDisplayName(url);
        if (!name.isEmpty())
            return name;
    }
#endif
    if (url.isLocalFile())
        return QFileInfo(url.toLocalFile()).fileName();
    const QString seg = url.path().split(QLatin1Char('/')).last();
    return QUrl::fromPercentEncoding(seg.toUtf8());
}

QString localPathForUrl(const QUrl &url, QString *error)
{
    if (url.isLocalFile())
        return url.toLocalFile();
#if defined(Q_OS_ANDROID)
    if (url.scheme() == QStringLiteral("content")) {
        const QString dest =
            importsDir() + QLatin1Char('/') + sanitizeFileName(displayNameForUrl(url));
        if (javaCopyUriToFile(url, dest))
            return dest;
        failMsg(error, QStringLiteral("Could not import the selected file"));
        return {};
    }
#endif
    return failMsg(error, QStringLiteral("Unsupported file location"));
}

bool setSensitiveClipboardText(const QString &text)
{
#if defined(Q_OS_ANDROID)
    const QJniObject activity = androidActivity();
    if (!activity.isValid())
        return false;
    const QJniObject textStr = QJniObject::fromString(text);
    return QJniObject::callStaticMethod<jboolean>(
        "org/aetherguard/AndroidFiles", "setSensitiveClipboard",
        "(Landroid/content/Context;Ljava/lang/String;)Z", activity.object(),
        textStr.object());
#else
    (void)text;
    return false;
#endif
}

bool hasAllFilesAccess()
{
#if defined(Q_OS_ANDROID)
    const QJniObject activity = androidActivity();
    if (!activity.isValid())
        return false;
    return QJniObject::callStaticMethod<jboolean>(
        "org/aetherguard/AndroidFiles", "isAllFilesAccessGranted",
        "(Landroid/content/Context;)Z", activity.object());
#else
    return true;
#endif
}

void requestAllFilesAccess()
{
#if defined(Q_OS_ANDROID)
    const QJniObject activity = androidActivity();
    if (!activity.isValid())
        return;
    QJniObject::callStaticMethod<jboolean>(
        "org/aetherguard/AndroidFiles", "requestAllFilesAccess",
        "(Landroid/content/Context;)Z", activity.object());
#endif
}

} // namespace ag::platform
