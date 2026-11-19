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

TEST_CASE("canRepairInstallationPermissions() walks only the registered installation")
{
    const QString installation(QLatin1String("C:/Users/me/AppData/Local/MEGAsync"));
    QString reason;

    SECTION("the registered installation, however it is spelled")
    {
        CHECK(UpdateTask::canRepairInstallationPermissions(
            installation,
            {QLatin1String("c:/users/ME/AppData/Local/MEGAsync/")},
            &reason));
        CHECK(reason.isEmpty());
    }

    SECTION("another folder than the registered ones")
    {
        CHECK_FALSE(UpdateTask::canRepairInstallationPermissions(
            installation,
            {QLatin1String("C:/ProgramData/MEGAsync"), QLatin1String("D:/MEGAsync")},
            &reason));
        CHECK(reason == QLatin1String("not the registered installation"));
    }

    SECTION("nothing registered: a copy run from elsewhere, or a development build")
    {
        CHECK_FALSE(UpdateTask::canRepairInstallationPermissions(installation, {}, &reason));
        CHECK(reason == QLatin1String("not registered by the installer"));
    }

    SECTION("no folder")
    {
        CHECK_FALSE(
            UpdateTask::canRepairInstallationPermissions(QString(), {installation}, &reason));
        CHECK(reason == QLatin1String("no folder"));
    }
}

#ifdef Q_OS_WINDOWS
#include "platform/WindowsAclTestUtils.h"

#include <QDir>
#include <QFile>
#include <QProcess>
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

    const bool runFromLink(UpdateTask::canRepairInstallationPermissions(linked, {installation()}));
    const bool registeredThroughLink(
        UpdateTask::canRepairInstallationPermissions(installation(), {linked}));

    // Removes the junction only, before QTemporaryDir cleans up
    QDir().rmdir(linked);

    CHECK(runFromLink);
    CHECK(registeredThroughLink);
}
#endif
