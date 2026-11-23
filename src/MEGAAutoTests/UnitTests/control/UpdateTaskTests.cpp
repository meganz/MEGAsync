#include "TestSingletons.h"
#include "UpdateTask.h"
#include <catch.hpp>

#include <QtGlobal>

TEST_CASE("needsInstallationPermissionsRepair() repairs once, and after an older version ran")
{
    SECTION("first start of a version that repairs")
    {
        CHECK(UpdateTask::needsInstallationPermissionsRepair(false, 0));
        CHECK(UpdateTask::needsInstallationPermissionsRepair(false, 60700));
        CHECK(UpdateTask::needsInstallationPermissionsRepair(false, 70000));
    }

    SECTION("later starts")
    {
        CHECK_FALSE(UpdateTask::needsInstallationPermissionsRepair(true, 70000));
        CHECK_FALSE(UpdateTask::needsInstallationPermissionsRepair(true, 70100));
        CHECK_FALSE(UpdateTask::needsInstallationPermissionsRepair(true, 0));
    }

    SECTION("back to a version whose updater left the permissions, then updated again")
    {
        CHECK(UpdateTask::needsInstallationPermissionsRepair(true, 60700));
        CHECK(UpdateTask::needsInstallationPermissionsRepair(true, 69999));
    }
}

TEST_CASE("canRepairInstallationPermissions() walks only the registered installation or the "
          "per-user installers' folder")
{
    const QString installation(QLatin1String("C:/Users/me/AppData/Local/MEGAsync"));
    const QString elsewhere(QLatin1String("C:/dev/MEGAsync/build"));
    QString reason;

    SECTION("the registered installation, however it is spelled")
    {
        CHECK(UpdateTask::canRepairInstallationPermissions(
            installation,
            {QLatin1String("c:/users/ME/AppData/Local/MEGAsync/")},
            QString(),
            &reason));
        CHECK(reason.isEmpty());
    }

    SECTION("another folder than the registered ones")
    {
        CHECK_FALSE(UpdateTask::canRepairInstallationPermissions(
            installation,
            {QLatin1String("C:/ProgramData/MEGAsync"), QLatin1String("D:/MEGAsync")},
            QString(),
            &reason));
        CHECK(reason == QLatin1String("not the registered installation"));
    }

    SECTION("the per-user installers' folder, registered nowhere (a standard user's installer "
            "before 6.3), however it is spelled")
    {
        CHECK(UpdateTask::canRepairInstallationPermissions(
            installation,
            {},
            QLatin1String("c:/users/ME/AppData/Local/MEGAsync/"),
            &reason));
        CHECK(reason.isEmpty());
    }

    SECTION("the per-user installers' folder, while other folders are registered")
    {
        CHECK(
            UpdateTask::canRepairInstallationPermissions(installation,
                                                         {QLatin1String("C:/ProgramData/MEGAsync")},
                                                         installation,
                                                         &reason));
        CHECK(reason.isEmpty());
    }

    SECTION("nothing registered: a copy run from elsewhere, or a development build")
    {
        CHECK_FALSE(
            UpdateTask::canRepairInstallationPermissions(elsewhere, {}, installation, &reason));
        CHECK(reason == QLatin1String("not registered by the installer"));
        reason.clear();
        CHECK_FALSE(
            UpdateTask::canRepairInstallationPermissions(elsewhere, {}, QString(), &reason));
        CHECK(reason == QLatin1String("not registered by the installer"));
    }

    SECTION("elsewhere, while the installation is registered")
    {
        CHECK_FALSE(UpdateTask::canRepairInstallationPermissions(elsewhere,
                                                                 {installation},
                                                                 installation,
                                                                 &reason));
        CHECK(reason == QLatin1String("not the registered installation"));
    }

    SECTION("no folder")
    {
        CHECK_FALSE(UpdateTask::canRepairInstallationPermissions(QString(),
                                                                 {installation},
                                                                 installation,
                                                                 &reason));
        CHECK(reason == QLatin1String("no folder"));
    }
}

#ifdef Q_OS_WINDOWS
#include "platform/WindowsAclTestUtils.h"

#include <QByteArrayList>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>

using namespace WindowsAclTestUtils;

// An installation folder with an inheritable entry, as the sparse package registration leaves
// it, and an update folder whose files are moved into it
class InstallationPermissionsTests
{
public:
    InstallationPermissionsTests()
    {
        ensurePlatformCreated();
        REQUIRE(mTempDir.isValid());
        REQUIRE(QDir(mTempDir.path()).mkpath(QLatin1String("installation")));
        REQUIRE(QDir(mTempDir.path()).mkpath(QLatin1String("update")));
        REQUIRE(
            grantRead(installation(), WinRestrictedCodeSid, SUB_CONTAINERS_AND_OBJECTS_INHERIT));
    }

protected:
    QString installation() const
    {
        return path(QLatin1String("installation"));
    }

    QString path(const QString& name) const
    {
        return mTempDir.filePath(name);
    }

    // Creates the file in the update folder and moves it into the installation, as the updaters do
    QString installFromUpdate(const QString& relativePath) const
    {
        const QString downloaded(path(QLatin1String("update/") + relativePath));
        REQUIRE(QFileInfo(downloaded).dir().mkpath(QLatin1String(".")));
        QFile file(downloaded);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.close();

        const QString installed(path(QLatin1String("installation/") + relativePath));
        REQUIRE(QFileInfo(installed).dir().mkpath(QLatin1String(".")));
        REQUIRE(QFile::rename(downloaded, installed));
        REQUIRE_FALSE(hasInheritedEntry(installed, WinRestrictedCodeSid));
        return installed;
    }

private:
    QTemporaryDir mTempDir;
};

TEST_CASE_METHOD(InstallationPermissionsTests,
                 "inheritInstallationPermissions() repairs the files an older updater moved in")
{
    const QString dll(installFromUpdate(QLatin1String("ShellExtX64.dll")));

    // A moved folder keeps its old permissions too
    const QString downloadedQml(path(QLatin1String("update/qml")));
    REQUIRE(QDir(downloadedQml).mkpath(QLatin1String(".")));
    QFile qmlFile(downloadedQml + QLatin1String("/Main.qml"));
    REQUIRE(qmlFile.open(QIODevice::WriteOnly));
    qmlFile.close();
    const QString qml(path(QLatin1String("installation/qml")));
    REQUIRE(QDir().rename(downloadedQml, qml));
    REQUIRE_FALSE(hasInheritedEntry(qml, WinRestrictedCodeSid));

    int failed(-1);
    CHECK(UpdateTask::inheritInstallationPermissions(installation(), false, &failed) == 3);

    CHECK(failed == 0);
    CHECK(hasInheritedEntry(dll, WinRestrictedCodeSid));
    CHECK(hasInheritedEntry(qml, WinRestrictedCodeSid));
    CHECK(hasInheritedEntry(qml + QLatin1String("/Main.qml"), WinRestrictedCodeSid));
    // The installation folder keeps its own entries
    CHECK(hasExplicitInheritableEntry(installation(), WinRestrictedCodeSid));
}

TEST_CASE_METHOD(InstallationPermissionsTests,
                 "inheritInstallationPermissions() keeps all users' read access when public")
{
    const QString dll(installFromUpdate(QLatin1String("ShellExtX64.dll")));

    int failed(-1);
    CHECK(UpdateTask::inheritInstallationPermissions(installation(), true, &failed) == 1);

    CHECK(failed == 0);
    CHECK(hasInheritedEntry(dll, WinRestrictedCodeSid));
    // Granted by makePubliclyReadable() after the reset
    CHECK(hasExplicitEntry(dll, WinBuiltinUsersSid));
}

TEST_CASE_METHOD(InstallationPermissionsTests,
                 "inheritInstallationPermissions() reports the items it cannot change")
{
    installFromUpdate(QLatin1String("ShellExtX64.dll"));
    const QString locked(installFromUpdate(QLatin1String("qml/locked.dll")));
    REQUIRE(restrictOwnerToRead(locked));

    int failed(-1);
    QStringList failedSamples;
    const int repaired(
        UpdateTask::inheritInstallationPermissions(installation(), false, &failed, &failedSamples));

    // ShellExtX64.dll and the qml folder
    CHECK(repaired == 2);
    CHECK(failed == 1);
    CHECK(failedSamples == QStringList{QLatin1String("qml/locked.dll")});
    CHECK_FALSE(hasInheritedEntry(locked, WinRestrictedCodeSid));
}

TEST_CASE_METHOD(InstallationPermissionsTests,
                 "inheritInstallationPermissions() leaves what a junction points to")
{
    // User data that a junction in the installation points to
    const QString userData(path(QLatin1String("user-data")));
    REQUIRE(QDir(userData).mkpath(QLatin1String(".")));
    const QString privateFile(userData + QLatin1String("/private.txt"));
    QFile file(privateFile);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.close();
    REQUIRE(grantRead(privateFile, WinBuiltinGuestsSid, NO_INHERITANCE));

    const QString junction(path(QLatin1String("installation/linked")));
    // mklink /J needs no privilege, unlike a symbolic link
    if (QProcess::execute(QLatin1String("cmd"),
                          {QLatin1String("/c"),
                           QLatin1String("mklink"),
                           QLatin1String("/J"),
                           QDir::toNativeSeparators(junction),
                           QDir::toNativeSeparators(userData)}) != 0)
    {
        SKIP("Unable to create a junction");
    }

    int failed(-1);
    const int repaired(UpdateTask::inheritInstallationPermissions(installation(), true, &failed));

    // Removes the junction only, before QTemporaryDir cleans up
    QDir().rmdir(junction);

    CHECK(repaired == 0);
    CHECK(failed == 0);
    CHECK(hasExplicitEntry(privateFile, WinBuiltinGuestsSid));
    CHECK_FALSE(hasInheritedEntry(privateFile, WinRestrictedCodeSid));
    // Nor made readable by all users
    CHECK_FALSE(hasExplicitEntry(privateFile, WinBuiltinUsersSid));
}

TEST_CASE_METHOD(InstallationPermissionsTests,
                 "makeInstallationPubliclyReadable() makes the installation readable by all users, "
                 "not what a junction in it points to")
{
    const QString dll(installFromUpdate(QLatin1String("ShellExtX64.dll")));
    const QString qmlFile(installFromUpdate(QLatin1String("qml/Main.qml")));

    // User data that a junction in the installation points to
    const QString userData(path(QLatin1String("user-data")));
    REQUIRE(QDir(userData).mkpath(QLatin1String("deeper")));
    const QString privateFile(userData + QLatin1String("/deeper/private.txt"));
    QFile file(privateFile);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.close();

    const QString junction(path(QLatin1String("installation/linked")));
    // mklink /J needs no privilege, unlike a symbolic link
    if (QProcess::execute(QLatin1String("cmd"),
                          {QLatin1String("/c"),
                           QLatin1String("mklink"),
                           QLatin1String("/J"),
                           QDir::toNativeSeparators(junction),
                           QDir::toNativeSeparators(userData)}) != 0)
    {
        SKIP("Unable to create a junction");
    }
    // Removes the junction only, before QTemporaryDir cleans up
    const auto removeJunction(qScopeGuard(
        [&junction]()
        {
            QDir().rmdir(junction);
        }));

    // ShellExtX64.dll, qml and qml/Main.qml
    CHECK(UpdateTask::makeInstallationPubliclyReadable(installation()) == 3);

    CHECK(hasExplicitEntry(dll, WinBuiltinUsersSid));
    CHECK(hasExplicitEntry(path(QLatin1String("installation/qml")), WinBuiltinUsersSid));
    CHECK(hasExplicitEntry(qmlFile, WinBuiltinUsersSid));
    // Nothing behind the junction, at any depth
    CHECK_FALSE(hasExplicitEntry(userData, WinBuiltinUsersSid));
    CHECK_FALSE(hasExplicitEntry(userData + QLatin1String("/deeper"), WinBuiltinUsersSid));
    CHECK_FALSE(hasExplicitEntry(privateFile, WinBuiltinUsersSid));
}

TEST_CASE_METHOD(InstallationPermissionsTests,
                 "canRepairInstallationPermissions() recognises the registered installation "
                 "through a link")
{
    const QString linked(path(QLatin1String("linked")));
    // mklink /J needs no privilege, unlike a symbolic link
    if (QProcess::execute(QLatin1String("cmd"),
                          {QLatin1String("/c"),
                           QLatin1String("mklink"),
                           QLatin1String("/J"),
                           QDir::toNativeSeparators(linked),
                           QDir::toNativeSeparators(installation())}) != 0)
    {
        SKIP("Unable to create a junction");
    }
    // Removes the junction only, before QTemporaryDir cleans up
    const auto removeJunction(qScopeGuard(
        [&linked]()
        {
            QDir().rmdir(linked);
        }));

    SECTION("run from the link, or registered through it")
    {
        CHECK(UpdateTask::canRepairInstallationPermissions(linked, {installation()}, QString()));
        CHECK(UpdateTask::canRepairInstallationPermissions(installation(), {linked}, QString()));
    }

    SECTION("the per-user installers' folder, run from the link or given through it")
    {
        CHECK(UpdateTask::canRepairInstallationPermissions(linked, {}, installation()));
        CHECK(UpdateTask::canRepairInstallationPermissions(installation(), {}, linked));
    }

    SECTION("another existing folder")
    {
        QString reason;
        CHECK_FALSE(UpdateTask::canRepairInstallationPermissions(path(QLatin1String("update")),
                                                                 {installation()},
                                                                 QString(),
                                                                 &reason));
        CHECK(reason == QLatin1String("not the registered installation"));
        CHECK_FALSE(UpdateTask::canRepairInstallationPermissions(path(QLatin1String("update")),
                                                                 {linked},
                                                                 QString()));
        reason.clear();
        CHECK_FALSE(UpdateTask::canRepairInstallationPermissions(path(QLatin1String("update")),
                                                                 {},
                                                                 linked,
                                                                 &reason));
        CHECK(reason == QLatin1String("not registered by the installer"));
    }
}
#endif

#ifdef Q_OS_WINDOWS
namespace
{
// Two installations of the running version, each with a file its keep-list does not name, and
// the data folder the cleanup request is read from
class PendingObsoleteCleanupTests
{
public:
    PendingObsoleteCleanupTests()
    {
        REQUIRE(mTempDir.isValid());
        REQUIRE(QDir(mTempDir.path()).mkpath(QLatin1String("data")));
        for (const QString& folder: {installation(), otherInstallation()})
        {
            REQUIRE(QDir(folder).mkpath(QLatin1String(".")));
            createFile(folder + QLatin1String("/MEGAsync.exe"));
            createFile(folder + QLatin1String("/obsolete.dll"));
        }
    }

protected:
    QString installation() const
    {
        return mTempDir.filePath(QLatin1String("installation"));
    }

    QString otherInstallation() const
    {
        return mTempDir.filePath(QLatin1String("other"));
    }

    QString path(const QString& name) const
    {
        return mTempDir.filePath(name);
    }

    QString requestPath() const
    {
        return path(QLatin1String("data/megasync.cleanup"));
    }

    // The request lines an update to the running version writes for the folder: format version,
    // version code, folder, application binary marker, then the keep-list (the binary only)
    static QByteArrayList cleanupRequest(const QString& scheduledFolder)
    {
        return {QByteArray("2"),
                QByteArray::number(Preferences::VERSION_CODE),
                QDir(scheduledFolder).absolutePath().toUtf8(),
                QByteArray("MEGAsync.exe"),
                QByteArray("MEGAsync.exe")};
    }

    // Writes the request, then starts from the given executable. Returns the messages logged.
    QStringList runRequest(const QByteArrayList& lines, const QString& runningExecutable) const
    {
        QFile request(requestPath());
        REQUIRE(request.open(QIODevice::WriteOnly));
        for (const QByteArray& line: lines)
        {
            request.write(line + '\n');
        }
        request.close();

        QStringList messages;
        UpdateTask::runPendingObsoleteCleanup(path(QLatin1String("data")),
                                              runningExecutable,
                                              [&messages](int, const QString& message)
                                              {
                                                  messages.append(message);
                                              });
        return messages;
    }

    // Requests the sweep of the folder as an update to the running version schedules it,
    // keeping the application binary only, then starts from the given executable. Returns the
    // messages logged.
    QStringList runCleanup(const QString& scheduledFolder, const QString& runningExecutable) const
    {
        return runRequest(cleanupRequest(scheduledFolder), runningExecutable);
    }

    // The obsolete file backups in the data folder
    QStringList backupFolders() const
    {
        const QDir data(path(QLatin1String("data")));
        QStringList folders;
        for (const QString& name:
             data.entryList({Preferences::OBSOLETE_BACKUP_FOLDER_NAME + QLatin1String("_*")},
                            QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
        {
            folders.append(data.absoluteFilePath(name));
        }
        return folders;
    }

    // The files in the obsolete file backups, relative to their backup, sorted
    QStringList backedUpFiles() const
    {
        QStringList files;
        for (const QString& folder: backupFolders())
        {
            QDirIterator iterator(folder,
                                  QDir::Files | QDir::Hidden | QDir::System,
                                  QDirIterator::Subdirectories);
            while (iterator.hasNext())
            {
                files.append(QDir(folder).relativeFilePath(iterator.next()));
            }
        }
        files.sort();
        return files;
    }

    static void createFile(const QString& filePath)
    {
        REQUIRE(QFileInfo(filePath).dir().mkpath(QLatin1String(".")));
        QFile file(filePath);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.close();
    }

private:
    QTemporaryDir mTempDir;
};
} // namespace

TEST_CASE_METHOD(PendingObsoleteCleanupTests,
                 "runPendingObsoleteCleanup() sweeps the installation it runs from, also when "
                 "started through a link")
{
    const QString linked(path(QLatin1String("linked")));
    // mklink /J needs no privilege, unlike a symbolic link
    if (QProcess::execute(QLatin1String("cmd"),
                          {QLatin1String("/c"),
                           QLatin1String("mklink"),
                           QLatin1String("/J"),
                           QDir::toNativeSeparators(linked),
                           QDir::toNativeSeparators(installation())}) != 0)
    {
        SKIP("Unable to create a junction");
    }

    runCleanup(installation(), linked + QLatin1String("/MEGAsync.exe"));

    // Removes the junction only, before QTemporaryDir cleans up
    QDir().rmdir(linked);

    CHECK_FALSE(QFile::exists(installation() + QLatin1String("/obsolete.dll")));
    CHECK(QFile::exists(installation() + QLatin1String("/MEGAsync.exe")));
}

TEST_CASE_METHOD(PendingObsoleteCleanupTests,
                 "runPendingObsoleteCleanup() leaves an installation it does not run from")
{
    SECTION("another installation of the same version")
    {
        runCleanup(otherInstallation(), installation() + QLatin1String("/MEGAsync.exe"));
    }

    SECTION("unknown running executable")
    {
        runCleanup(otherInstallation(), QString());
    }

    SECTION("running executable that does not exist")
    {
        runCleanup(otherInstallation(), path(QLatin1String("missing/MEGAsync.exe")));
    }

    CHECK(QFile::exists(otherInstallation() + QLatin1String("/obsolete.dll")));
    CHECK(QFile::exists(otherInstallation() + QLatin1String("/MEGAsync.exe")));
}

TEST_CASE_METHOD(PendingObsoleteCleanupTests,
                 "runPendingObsoleteCleanup() and canRepairInstallationPermissions() recognise the "
                 "installation through a short name")
{
    const std::wstring longPath(QDir::toNativeSeparators(installation()).toStdWString());
    std::wstring shortPath(MAX_PATH, L'\0');
    const DWORD length(GetShortPathNameW(longPath.c_str(),
                                         shortPath.data(),
                                         static_cast<DWORD>(shortPath.size())));
    REQUIRE(length > 0);
    REQUIRE(length < shortPath.size());
    shortPath.resize(length);
    const QString shortInstallation(QDir::fromNativeSeparators(QString::fromStdWString(shortPath)));
    if (shortInstallation.compare(installation(), Qt::CaseInsensitive) == 0)
    {
        SKIP("No short names on this volume");
    }

    CHECK(UpdateTask::canRepairInstallationPermissions(shortInstallation,
                                                       {installation()},
                                                       QString()));
    CHECK(UpdateTask::canRepairInstallationPermissions(installation(),
                                                       {shortInstallation},
                                                       QString()));
    CHECK(UpdateTask::canRepairInstallationPermissions(shortInstallation, {}, installation()));
    CHECK(UpdateTask::canRepairInstallationPermissions(installation(), {}, shortInstallation));

    QStringList messages;
    SECTION("running from the short name")
    {
        messages = runCleanup(installation(), shortInstallation + QLatin1String("/MEGAsync.exe"));
    }

    SECTION("scheduled with the short name")
    {
        messages = runCleanup(shortInstallation, installation() + QLatin1String("/MEGAsync.exe"));
    }

    INFO(messages.join(QLatin1Char('\n')).toStdString());
    CHECK_FALSE(QFile::exists(installation() + QLatin1String("/obsolete.dll")));
    CHECK(QFile::exists(installation() + QLatin1String("/MEGAsync.exe")));
}

TEST_CASE_METHOD(PendingObsoleteCleanupTests,
                 "runPendingObsoleteCleanup() leaves a link in the installation and what it points "
                 "to")
{
    const QString userData(path(QLatin1String("user-data")));
    const QString privateFile(userData + QLatin1String("/private.txt"));
    createFile(privateFile);

    const QString junction(installation() + QLatin1String("/linked"));
    // mklink /J needs no privilege, unlike a symbolic link
    if (QProcess::execute(QLatin1String("cmd"),
                          {QLatin1String("/c"),
                           QLatin1String("mklink"),
                           QLatin1String("/J"),
                           QDir::toNativeSeparators(junction),
                           QDir::toNativeSeparators(userData)}) != 0)
    {
        SKIP("Unable to create a junction");
    }
    // Removes the junction only, before QTemporaryDir cleans up: where it was created, and in
    // the backup in case the sweep moved it
    const auto removeJunction(qScopeGuard(
        [this, &junction]()
        {
            QDir().rmdir(junction);
            for (const QString& folder: backupFolders())
            {
                QDir().rmdir(folder + QLatin1String("/linked"));
            }
        }));

    const QStringList messages(
        runCleanup(installation(), installation() + QLatin1String("/MEGAsync.exe")));
    const QStringList backedUp(backedUpFiles());

    INFO(messages.join(QLatin1Char('\n')).toStdString());
    INFO("Backed up: " << backedUp.join(QLatin1String(", ")).toStdString());
    CHECK(QFileInfo(junction).isJunction());
    CHECK(QFile::exists(privateFile));
    CHECK(messages.contains(QLatin1String("Leaving non-installation link in place: linked")));
    CHECK(messages.contains(
        QLatin1String("Obsolete install file cleanup completed. Files removed: 1, skipped: 1")));
    // Only the obsolete file was moved, nothing from the link's target
    CHECK(backedUp == QStringList{QLatin1String("obsolete.dll")});
}

TEST_CASE_METHOD(PendingObsoleteCleanupTests,
                 "runPendingObsoleteCleanup() skips a file in use without copying it")
{
    // QFile does not share delete access, so the file cannot be moved while it is open
    QFile inUse(installation() + QLatin1String("/obsolete.dll"));
    REQUIRE(inUse.open(QIODevice::ReadOnly));

    const QStringList messages(
        runCleanup(installation(), installation() + QLatin1String("/MEGAsync.exe")));
    inUse.close();
    const QStringList backedUp(backedUpFiles());

    INFO(messages.join(QLatin1Char('\n')).toStdString());
    INFO("Backed up: " << backedUp.join(QLatin1String(", ")).toStdString());
    CHECK(QFile::exists(installation() + QLatin1String("/obsolete.dll")));
    CHECK(backedUp.isEmpty());
    // The rename's own error (ERROR_SHARING_VIOLATION), not the one of a copy fallback
    CHECK_FALSE(
        messages
            .filter(QRegularExpression(QLatin1String(
                "^Error moving obsolete file .*/obsolete\\.dll to backup .*\\(error 32\\)$")))
            .isEmpty());
    CHECK(messages.contains(
        QLatin1String("Obsolete install file cleanup completed. Files removed: 0, skipped: 1")));
}

TEST_CASE_METHOD(PendingObsoleteCleanupTests,
                 "runPendingObsoleteCleanup() moves obsolete files to the backup and prunes "
                 "emptied folders")
{
    createFile(installation() + QLatin1String("/old/sub/a.dll"));

    const QStringList messages(
        runCleanup(installation(), installation() + QLatin1String("/MEGAsync.exe")));
    const QStringList backedUp(backedUpFiles());

    INFO(messages.join(QLatin1Char('\n')).toStdString());
    INFO("Backed up: " << backedUp.join(QLatin1String(", ")).toStdString());
    CHECK_FALSE(QFileInfo::exists(installation() + QLatin1String("/old")));
    CHECK(QFile::exists(installation() + QLatin1String("/MEGAsync.exe")));
    CHECK(backedUp == QStringList({QLatin1String("obsolete.dll"), QLatin1String("old/sub/a.dll")}));
    CHECK(messages.contains(
        QLatin1String("Obsolete install file cleanup completed. Files removed: 2, skipped: 0")));
}

TEST_CASE_METHOD(PendingObsoleteCleanupTests,
                 "runPendingObsoleteCleanup() discards a request it cannot trust")
{
    QByteArrayList lines(cleanupRequest(installation()));
    QString runningExecutable(installation() + QLatin1String("/MEGAsync.exe"));
    QString reason;

    SECTION("another format version")
    {
        lines[0] = QByteArray("1");
        reason = QLatin1String("unsupported pending cleanup file format");
    }

    SECTION("scheduled by another version")
    {
        lines[1] = QByteArray::number(Preferences::VERSION_CODE - 1);
        reason = QLatin1String("scheduled by version");
    }

    SECTION("a marker outside the installation")
    {
        // Present, named in the keep-list and the running executable: only its form is refused
        createFile(path(QLatin1String("MEGAsync.exe")));
        lines[3] = QByteArray("../MEGAsync.exe");
        lines[4] = QByteArray("../MEGAsync.exe");
        runningExecutable = path(QLatin1String("MEGAsync.exe"));
        reason = QLatin1String("unexpected installation path");
    }

    SECTION("a marker the keep-list does not name")
    {
        lines[4] = QByteArray("other.dll");
        reason = QLatin1String("unexpected installation path");
    }

    const QStringList messages(runRequest(lines, runningExecutable));
    const QStringList backedUp(backedUpFiles());

    INFO(messages.join(QLatin1Char('\n')).toStdString());
    INFO("Backed up: " << backedUp.join(QLatin1String(", ")).toStdString());
    CHECK(QFile::exists(installation() + QLatin1String("/obsolete.dll")));
    CHECK(QFile::exists(installation() + QLatin1String("/MEGAsync.exe")));
    CHECK(backedUp.isEmpty());
    // Consumed all the same
    CHECK_FALSE(QFile::exists(requestPath()));
    CHECK_FALSE(messages.filter(reason).isEmpty());
}
#endif
