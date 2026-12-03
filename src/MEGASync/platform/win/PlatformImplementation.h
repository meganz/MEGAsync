#ifndef WINDOWSPLATFORM_H
#define WINDOWSPLATFORM_H

#include "AbstractPlatform.h"
#include "win/WinThemeWatcher.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QMenu>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QThread>
#include <QTimer>

#include <string>
#include <vector>

class SnippingToolSettings;
class WinShellDispatcherTask;

class PlatformImplementation : public AbstractPlatform
{
private:

    HRESULT CreateLink(LPCWSTR lpszPathObj, LPCWSTR lpszPathLink, LPCWSTR lpszDesc, LPCWSTR pszIconfile=NULL, int iIconindex=0);
    LPTSTR getCurrentSid();

public:
    PlatformImplementation() = default;

    void initialize(int argc, char *argv[]) override;
    void prepareForSync() override;
    bool enableTrayIcon(QString executable) override;
    void unHideTrayIcon() override;
    void notifyItemChange(const QString& localPath, int newState) override;
    void notifySyncFileChange(std::string *localPath, int newState) override;
    bool startOnStartup(bool value) override;
    bool isStartOnStartupActive() override;
    bool showInFolder(QString pathIn) override;
    void startShellDispatcher(MegaApplication *receiver) override;
    void stopShellDispatcher() override;
    void syncFolderAdded(QString syncPath, QString syncName, QString syncID) override;
    void syncFolderRemoved(QString syncPath, QString syncName, QString syncID) override;
    void notifyRestartSyncFolders() override;
    void notifyAllSyncFoldersAdded() override;
    void notifyAllSyncFoldersRemoved() override;
    QByteArray encrypt(QByteArray data, QByteArray key) override;
    QByteArray decrypt(QByteArray data, QByteArray key) override;
    QByteArray getLocalStorageKey() override;
    QString getDefaultOpenApp(QString extension) override;
    void enableDialogBlur(QDialog *dialog) override;
    bool registerUpdateJob() override;
    void uninstall() override;
    bool isUserActive() override;
    QString getDeviceName() override;

    void addSyncToLeftPane(QString syncPath, QString syncName, QString uuid) override;
    void removeSyncFromLeftPane(QString syncPath) override;
    void removeAllSyncsFromLeftPane() override;

    void disableContextMenu(bool isDisabled) override;

    bool makePubliclyReadable(const QString& fileName) override;
    bool inheritParentPermissions(const QString& path) override;
    QStringList registeredInstallationFolders() override;
    QString defaultPerUserInstallationFolder() override;
    bool setHidden(const QString& path) override;
    bool isRestrictedToOwner(const QString& path) override;
    bool restrictToOwner(const QString& path) override;
    void updateDisplayVersionAfterAutoUpdate(int versionCode, bool isPublic) override;

    void streamWithApp(const QString& app, const QString& url) override;
    void processSymLinks() override;
    bool loadThemeResource(const QString& theme) override;

    DriveSpaceData getDriveData(const QString &path) override;

    // AutoUpdate tasks
    void runPostAutoUpdateStep() override;
    Preferences::ThemeAppeareance getPanelTheme() const override;

#if defined(ENABLE_SDK_ISOLATED_GFX)
    QString getGfxProviderPath() override;
#endif

    static void notify(const std::string& path);

    void calculateInfoDialogCoordinates(const QRect& rect, int *posx, int *posy) override;
    void pinOnTaskbar() override;

    std::string toLocalEncodedPath(const QString& path) const override;

    QString getArchUpdateString() const override;

    Preferences::SystemColorScheme getCurrentThemeAppearance() const override;
    void applyCurrentThemeOnCurrentDialogFrame(QWindow* window) override;
    void raiseToForeground(QWidget* widget) override;
    void raiseToForeground(QWindow* window) override;

    void setRenderingBackend() const override;

    void disconnectAccessibilityClients() override;

    QStringList getScreenshotsLocation() override;
    bool isScreenshotsLocationPending() const override;

private:
    void removeSyncFromLeftPane(QString syncPath, QString syncName, QString uuid);

    void notifyItemChange(const QString& localPath, std::shared_ptr<AbstractShellNotifier> notifier);

    void startThemeMonitor() override;

    QString findMimeType(const QString& extensionWithDot);
    QString findAssociatedExecutable(const QString& extensionWithDot);
    QString findAssociatedModernApp(const QString& extensionWithDot);
    QString getDefaultVideoPlayer();

    static bool isTraditionalApp(const QString& app);
    QString buildWindowsModernAppCommand(const QString& app);

    QString findAssociatedData(const ASSOCSTR type, const QString& extensionWithDot);
    static QString buildAssociatedRegKey(const QString& extensionWithDot);
    static QString buildEditCommandRegKey(const QString& appId);
    static QString readEditCommand(const QString& regKey);

    static QString readAppIdFromRegistry(const QString& regKey);
    static int getRegKeyValuesCount(HKEY regKey);
    static QString getRegKeyValue(HKEY regKey, const int valueIndex);
    static bool openRegistry(HKEY baseKey, const QString& regKeyPath, HKEY& openedKey);

    std::vector<BYTE> readFileLocked(const std::wstring& path, bool& inUse);
    QString resolveSnippingToolFolder(const std::wstring& userClassesDat, const QString& token);
    static QString resolveVolumeGuidPath(const QString& path);
    // Created by the first getScreenshotsLocation(); owned through parenting.
    SnippingToolSettings* mSnippingToolSettings = nullptr;
    QTimer* mScreenshotsLocationRetryTimer = nullptr;
    // Quick retries left after the Snipping Tool exited (see getScreenshotsLocation()).
    int mScreenshotsLocationFastRetries = 0;
    bool mScreenshotsLocationPending = false;
    // Last token resolved and the folder it named. A token always names the
    // same folder (picking another one issues a new token), so this answers
    // while the hive is locked and the folder is not dropped meanwhile.
    QString mSnippingToolToken;
    QString mSnippingToolFolder;
    // Token whose failure to resolve was last logged: getScreenshotsLocation()
    // is polled, and the same failure is reported once rather than every pass.
    QString mSnippingToolLoggedToken;

    WinShellDispatcherTask* shellDispatcherTask = nullptr;
    // Transitional legacy-name dispatcher (best-effort).
    WinShellDispatcherTask* legacyShellDispatcherTask = nullptr;
    std::shared_ptr<AbstractShellNotifier> mSyncFileNotifier = nullptr;
    QPointer<WinThemeWatcher> watcher;
};

#endif // WINDOWSPLATFORM_H
