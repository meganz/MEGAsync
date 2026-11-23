#ifndef UPDATETASK_H
#define UPDATETASK_H

#include "megaapi.h"
#include "Preferences.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStringList>
#include <QThread>
#include <QTimer>

#include <functional>

class UpdateTask : public QObject
{
    Q_OBJECT

public:
    explicit UpdateTask(mega::MegaApi *megaApi, QString appFolder, bool isPublic = false, QObject *parent = 0);
    ~UpdateTask();

    // Receives mega::MegaApi::LOG_LEVEL_* messages from the startup sweep, which runs
    // before the MegaApi logger is available.
    using CleanupLogger = std::function<void(int logLevel, const QString& message)>;

    // Applies the obsolete-file cleanup scheduled by the last applied update (see
    // schedulePendingObsoleteCleanup). Must be called early at application start, before
    // the app bundle symlinks are recreated (the sweep removes any symlink that is not
    // part of the update manifest), and only while holding the single-instance lock, so
    // files are never pulled from under a still-running previous version. The request is
    // only honored when the running binary (runningExecutablePath) is the exact version
    // and installation that scheduled it; an installation refreshed by other means in
    // the meantime, or a request naming another installation, is left untouched.
    static void runPendingObsoleteCleanup(const QString& dataPath,
                                          const QString& runningExecutablePath,
                                          const CleanupLogger& logger);

    // Resets every item under `installationFolder`, not the folder itself, to the permissions it
    // inherits, then makes it readable by all users when `isPublic`. Links are skipped: their
    // targets are outside the installation. Returns the number of items reset; `failedCount`
    // receives the number of failures, and `failedSamples` the first few items that failed,
    // relative to `installationFolder`.
    static int inheritInstallationPermissions(const QString& installationFolder,
                                              bool isPublic,
                                              int* failedCount,
                                              QStringList* failedSamples = nullptr);

    // Makes every item under `installationFolder`, not the folder itself, readable by all users.
    // Links are skipped, as by inheritInstallationPermissions(). Returns the number of items
    // changed.
    static int makeInstallationPubliclyReadable(const QString& installationFolder);

    // Whether to run inheritInstallationPermissions() at this start: if it never ran, and after
    // a version whose updater left the permissions it found (back to it, then updated again).
    // `previousRunVersion` is the version that ran before this one, 0 if unknown.
    static bool needsInstallationPermissionsRepair(bool repairedBefore, int previousRunVersion);

    // Whether inheritInstallationPermissions() may walk `installationFolder`: only one of the
    // folders the installer registered (`registeredFolders`), or the folder the per-user
    // installers install into (`defaultPerUserFolder`, empty for none), registered or not:
    // installers before 6.3 registered a per-user installation only where a standard user cannot
    // write. On Windows, existing folders are compared by identity, so links and short names make
    // no difference; otherwise as paths, case-insensitively. A build run from anywhere else never
    // resets that tree. `reason` receives why the folder is refused.
    static bool canRepairInstallationPermissions(const QString& installationFolder,
                                                 const QStringList& registeredFolders,
                                                 const QString& defaultPerUserFolder,
                                                 QString* reason = nullptr);

protected:
   void initialCleanup();
   void finalCleanup();
   void postponeUpdate();
   void downloadFile(const QUrl& url);
   QString readNextLine(QNetworkReply *reply);
   bool processUpdateFile(QNetworkReply *reply);
   bool processFile(QNetworkReply *reply);
   bool performUpdate();
   void rollbackUpdate(int fileNum);
   void schedulePendingObsoleteCleanup();
   static void sweepObsoleteFiles(const QDir& appFolder,
                                  const QDir& backupFolder,
                                  const QStringList& manifestPaths,
                                  const CleanupLogger& logger);
   void addToSignature(QString value);
   void addToSignature(QByteArray bytes);
   void initSignature();
   bool checkSignature(QString value);
   bool alreadyInstalled(QString relativePath, QString fileSignature);
   bool alreadyDownloaded(QString relativePath, QString fileSignature);
   bool alreadyExists(QString absolutePath, QString fileSignature);

   std::shared_ptr<Preferences> preferences;
   QStringList downloadURLs;
   QStringList localPaths;
   QStringList fileSignatures;
   QStringList manifestLocalPaths;
   QNetworkAccessManager *m_WebCtrl;
   mega::MegaHashSignature *signatureChecker;
   char signature[512];
   int updateVersion;
   int currentFile;
   QDir updateFolder;
   QDir backupFolder;
   QDir appFolder;
   QString basePath;
   QTimer *updateTimer;
   QTimer *timeoutTimer;
   bool forceInstall;
   bool running;
   bool forceCheck;
   bool isPublic;
   mega::MegaApi *megaApi;

signals:
   void updateCompleted();
   void updateAvailable(bool requested);
   void updateNotFound(bool requested);
   void installingUpdate(bool requested);
   void updateError();

private slots:
   void downloadFinished(QNetworkReply* reply);
   void onProxyAuthenticationRequired(const QNetworkProxy&, QAuthenticator*);

public slots:
   void startUpdateThread();
   void installUpdate();
   void checkForUpdates();
   void tryUpdate();
   void onTimeout();
};

#endif // UPDATETASK_H
