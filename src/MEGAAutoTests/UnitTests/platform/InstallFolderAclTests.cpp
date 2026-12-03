#include <QtGlobal>

#ifdef Q_OS_WINDOWS
#include "../../../MEGAShellExt/ModernShellContextMenu/utilities/InstallFolderAcl.h"
#include "platform/WindowsAclTestUtils.h"
#include <catch.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <sddl.h>

using namespace WindowsAclTestUtils;

namespace
{
std::filesystem::path nativePath(const QString& path)
{
    return std::filesystem::path(QDir::toNativeSeparators(path).toStdWString());
}

bool createFile(const QString& filePath)
{
    QFile file(filePath);
    const bool created(file.open(QIODevice::WriteOnly));
    file.close();
    return created;
}

bool icacls(const QString& path, const QStringList& arguments)
{
    return QProcess::execute(QLatin1String("icacls"),
                             QStringList{QDir::toNativeSeparators(path)} + arguments) == 0;
}

// Gives the folder entries of its own like those the package registration adds, one of them
// conditional, and keeps what it inherits
bool setPackageEntries(const QString& folder)
{
    PSECURITY_DESCRIPTOR securityDescriptor(nullptr);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:AI(A;OICI;0x1200a9;;;RC)"
            L"(XA;OICI;0x1200a9;;;BU;(WIN://SYSAPPID Contains \"MEGASyncShellSparse_test\"))",
            SDDL_REVISION_1,
            &securityDescriptor,
            nullptr))
    {
        return false;
    }

    BOOL present(FALSE);
    BOOL defaulted(FALSE);
    PACL dacl(nullptr);
    std::wstring nativeFolder(QDir::toNativeSeparators(folder).toStdWString());
    const bool set(
        GetSecurityDescriptorDacl(securityDescriptor, &present, &dacl, &defaulted) && present &&
        SetNamedSecurityInfoW(nativeFolder.data(),
                              SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                              nullptr,
                              nullptr,
                              dacl,
                              nullptr) == ERROR_SUCCESS);
    LocalFree(securityDescriptor);
    return set;
}

// The number of the item's own entries, of any type, or -1 when they cannot be read
int ownEntryCount(const QString& itemPath)
{
    const std::wstring nativeItem(QDir::toNativeSeparators(itemPath).toStdWString());
    PACL dacl(nullptr);
    PSECURITY_DESCRIPTOR securityDescriptor(nullptr);
    if (GetNamedSecurityInfoW(nativeItem.c_str(),
                              SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION,
                              nullptr,
                              nullptr,
                              &dacl,
                              nullptr,
                              &securityDescriptor) != ERROR_SUCCESS ||
        !dacl)
    {
        LocalFree(securityDescriptor);
        return -1;
    }

    int count(0);
    for (DWORD index = 0; index < dacl->AceCount; ++index)
    {
        ACE_HEADER* ace(nullptr);
        if (GetAce(dacl, index, reinterpret_cast<void**>(&ace)) && !(ace->AceFlags & INHERITED_ACE))
        {
            count++;
        }
    }
    LocalFree(securityDescriptor);
    return count;
}
}

// An installation folder holding MEGAsync.exe, with entries of its own like those the Windows 11
// context menu package registration leaves: NT AUTHORITY\RESTRICTED, and Users for the package's
// processes only (a conditional entry). In the temporary folder unless `base` says otherwise.
class InstallFolderAclTests
{
public:
    explicit InstallFolderAclTests(const QString& base = QDir::tempPath()):
        mTempDir(base + QLatin1String("/InstallFolderAclTests-XXXXXX"))
    {
        const bool temporaryFolder(base == QDir::tempPath());
        if (!temporaryFolder && !mTempDir.isValid())
        {
            SKIP("Unable to create a folder in " << base.toStdString());
        }
        REQUIRE(mTempDir.isValid());
        // An all-users installation cannot be reset
        if (temporaryFolder && InstallFolderAcl::isInProgramData(nativePath(mTempDir.path())))
        {
            SKIP("The temporary folder is inside ProgramData");
        }
        // QTemporaryDir is owner-only: give the installation's parent an entry to pass down
        REQUIRE(grantRead(mTempDir.path(), WinBuiltinUsersSid, SUB_CONTAINERS_AND_OBJECTS_INHERIT));
        REQUIRE(QDir(mTempDir.path()).mkpath(QLatin1String("installation")));
        REQUIRE(createFile(installation() + QLatin1String("/MEGAsync.exe")));
        REQUIRE(setPackageEntries(installation()));
        REQUIRE(hasExplicitInheritableEntry(installation(), WinRestrictedCodeSid));
        REQUIRE(ownEntryCount(installation()) == 2);
    }

    QString installation() const
    {
        return path(QLatin1String("installation"));
    }

    QString path(const QString& name) const
    {
        return mTempDir.filePath(name);
    }

private:
    QTemporaryDir mTempDir;
};

TEST_CASE("InstallFolderAcl::isSystemFolder() recognises system and shared folders")
{
    for (const char* variable: {"LOCALAPPDATA",
                                "APPDATA",
                                "ProgramData",
                                "USERPROFILE",
                                "PUBLIC",
                                "ProgramFiles",
                                "ProgramW6432",
                                "CommonProgramW6432",
                                "SystemRoot"})
    {
        const QString folder(qEnvironmentVariable(variable));
        if (folder.isEmpty())
        {
            // An empty path would match as a drive root
            WARN("Not set: " << variable);
            continue;
        }
        CAPTURE(variable);
        CHECK(InstallFolderAcl::isSystemFolder(nativePath(folder)));
    }
    CHECK(InstallFolderAcl::isSystemFolder(
        nativePath(qEnvironmentVariable("SystemDrive") + QLatin1String("\\"))));
    // The drive root as reset() checks it: the final path of the open folder
    CHECK(InstallFolderAcl::isSystemFolder(nativePath(
        QLatin1String("\\\\?\\") + qEnvironmentVariable("SystemDrive") + QLatin1String("\\"))));
    // Another spelling of the same folder
    CHECK(InstallFolderAcl::isSystemFolder(
        nativePath(qEnvironmentVariable("ProgramData").toUpper() + QLatin1String("\\."))));
    // The drive root named by its volume (a volume GUID path)
    const QString systemRoot(qEnvironmentVariable("SystemDrive") + QLatin1String("\\"));
    wchar_t volumeName[MAX_PATH] = {0};
    REQUIRE(
        GetVolumeNameForVolumeMountPointW(systemRoot.toStdWString().c_str(), volumeName, MAX_PATH));
    const QString volumeRoot(QString::fromWCharArray(volumeName));
    CHECK(InstallFolderAcl::isSystemFolder(nativePath(volumeRoot)));
    // Other spellings of the drive root
    CHECK(InstallFolderAcl::isSystemFolder(nativePath(systemRoot + QLatin1String("."))));
    CHECK(InstallFolderAcl::isSystemFolder(nativePath(systemRoot + QLatin1String("Windows\\.."))));

    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());
    CHECK_FALSE(InstallFolderAcl::isSystemFolder(nativePath(tempDir.path())));
    CHECK_FALSE(
        InstallFolderAcl::isSystemFolder(nativePath(QLatin1String("\\\\?\\") + tempDir.path())));
    // A folder below the root stays an ordinary one when its volume names it
    const QString nativeTempDir(QDir::toNativeSeparators(tempDir.path()));
    if (nativeTempDir.startsWith(systemRoot, Qt::CaseInsensitive))
    {
        CHECK_FALSE(InstallFolderAcl::isSystemFolder(
            nativePath(volumeRoot + nativeTempDir.mid(systemRoot.size()))));
    }
}

TEST_CASE_METHOD(InstallFolderAclTests,
                 "InstallFolderAcl::reset() gives every item the folder's permissions again")
{
    // A file an update moved in from a folder with other permissions keeps them
    const QString elsewhere(path(QLatin1String("elsewhere")));
    REQUIRE(QDir(elsewhere).mkpath(QLatin1String(".")));
    REQUIRE(grantRead(elsewhere, WinBuiltinGuestsSid, SUB_CONTAINERS_AND_OBJECTS_INHERIT));
    REQUIRE(createFile(elsewhere + QLatin1String("/ShellExtX64.dll")));
    const QString moved(installation() + QLatin1String("/ShellExtX64.dll"));
    REQUIRE(QFile::rename(elsewhere + QLatin1String("/ShellExtX64.dll"), moved));
    REQUIRE(hasInheritedEntry(moved, WinBuiltinGuestsSid));
    REQUIRE_FALSE(hasInheritedEntry(moved, WinRestrictedCodeSid));
    // An item's own entry, as the installer gives some files
    const QString megasync(installation() + QLatin1String("/MEGAsync.exe"));
    REQUIRE(grantRead(megasync, WinBuiltinGuestsSid, NO_INHERITANCE));

    CHECK(InstallFolderAcl::canReset(nativePath(installation())));
    CHECK(InstallFolderAcl::reset(nativePath(installation())));

    // The folder's own entries are gone, the conditional one included, and the moved file
    // inherits from it again
    CHECK(ownEntryCount(installation()) == 0);
    CHECK_FALSE(hasInheritedEntry(moved, WinBuiltinGuestsSid));
    // What the folder inherits from its parent stays, and so do the items' own entries
    CHECK(hasInheritedEntry(installation(), WinBuiltinUsersSid));
    CHECK(hasInheritedEntry(moved, WinBuiltinUsersSid));
    CHECK(hasExplicitEntry(megasync, WinBuiltinGuestsSid));
}

TEST_CASE_METHOD(InstallFolderAclTests,
                 "InstallFolderAcl::reset() does not reach through a link inside the folder")
{
    // A folder elsewhere whose items inherit an entry the installation does not pass down
    const QString other(path(QLatin1String("other")));
    REQUIRE(QDir(other).mkpath(QLatin1String(".")));
    REQUIRE(grantRead(other, WinBuiltinGuestsSid, SUB_CONTAINERS_AND_OBJECTS_INHERIT));
    const QString outside(other + QLatin1String("/outside"));
    REQUIRE(QDir(outside).mkpath(QLatin1String(".")));
    const QString outsideFile(outside + QLatin1String("/data.txt"));
    REQUIRE(createFile(outsideFile));
    REQUIRE(hasInheritedEntry(outsideFile, WinBuiltinGuestsSid));

    const QString junction(installation() + QLatin1String("/linked"));
    if (QProcess::execute(QLatin1String("cmd"),
                          {QLatin1String("/c"),
                           QLatin1String("mklink"),
                           QLatin1String("/J"),
                           QDir::toNativeSeparators(junction),
                           QDir::toNativeSeparators(outside)}) != 0)
    {
        SKIP("Unable to create a junction");
    }

    const bool reset(InstallFolderAcl::reset(nativePath(installation())));
    // Removes the junction only, before QTemporaryDir cleans up
    QDir().rmdir(junction);

    CHECK(reset);
    // Followed, the reset would have made them inherit from the installation instead
    CHECK(hasInheritedEntry(outside, WinBuiltinGuestsSid));
    CHECK(hasInheritedEntry(outsideFile, WinBuiltinGuestsSid));
}

TEST_CASE_METHOD(InstallFolderAclTests,
                 "InstallFolderAcl::reset() refuses a folder without MEGAsync.exe")
{
    REQUIRE(QFile::remove(installation() + QLatin1String("/MEGAsync.exe")));

    CHECK_FALSE(InstallFolderAcl::canReset(nativePath(installation())));
    CHECK_FALSE(InstallFolderAcl::reset(nativePath(installation())));
    CHECK(hasExplicitInheritableEntry(installation(), WinRestrictedCodeSid));
}

TEST_CASE_METHOD(InstallFolderAclTests,
                 "InstallFolderAcl::reset() refuses what is not an absolute folder")
{
    // An entry of its own, which a reset of the file would remove
    const QString megasync(installation() + QLatin1String("/MEGAsync.exe"));
    REQUIRE(grantRead(megasync, WinBuiltinGuestsSid, NO_INHERITANCE));

    const auto checkRefused = [](const std::filesystem::path& refused)
    {
        CHECK_FALSE(InstallFolderAcl::canReset(refused));
        CHECK_FALSE(InstallFolderAcl::reset(refused));
    };

    SECTION("an empty path")
    {
        checkRefused(std::filesystem::path());
    }

    SECTION("a relative path")
    {
        // Relative to the working directory, made the installation's parent meanwhile
        const QString previousCurrent(QDir::currentPath());
        REQUIRE(QDir::setCurrent(path(QLatin1String("."))));
        const auto restoreCurrent(qScopeGuard(
            [&previousCurrent]()
            {
                QDir::setCurrent(previousCurrent);
            }));
        REQUIRE(QFileInfo(QLatin1String("installation/MEGAsync.exe")).isFile());

        checkRefused(std::filesystem::path(L"installation"));
    }

    SECTION("a file")
    {
        checkRefused(nativePath(megasync));
    }

    SECTION("a missing folder")
    {
        checkRefused(nativePath(path(QLatin1String("missing"))));
    }

    CHECK(ownEntryCount(installation()) == 2);
    CHECK(hasExplicitInheritableEntry(installation(), WinRestrictedCodeSid));
    CHECK(hasExplicitEntry(megasync, WinBuiltinGuestsSid));
}

TEST_CASE_METHOD(InstallFolderAclTests, "InstallFolderAcl::reset() refuses a protected folder")
{
    // Turns the inherited entries into the folder's own: resetting would grant what its parent
    // grants, which its own entries may not
    REQUIRE(icacls(installation(), {QLatin1String("/inheritance:d")}));

    CHECK_FALSE(InstallFolderAcl::canReset(nativePath(installation())));
    CHECK_FALSE(InstallFolderAcl::reset(nativePath(installation())));
    CHECK(hasExplicitInheritableEntry(installation(), WinRestrictedCodeSid));
}

TEST_CASE_METHOD(InstallFolderAclTests,
                 "InstallFolderAcl::reset() refuses a folder with an explicit deny entry")
{
    // Removing it would give back the access it denies
    REQUIRE(icacls(installation(), {QLatin1String("/deny"), QLatin1String("*S-1-5-32-546:(R)")}));

    CHECK_FALSE(InstallFolderAcl::canReset(nativePath(installation())));
    CHECK_FALSE(InstallFolderAcl::reset(nativePath(installation())));
    CHECK(hasExplicitInheritableEntry(installation(), WinRestrictedCodeSid));
}

TEST_CASE_METHOD(InstallFolderAclTests,
                 "InstallFolderAcl::reset() refuses a folder with an OWNER RIGHTS entry")
{
    // It limits what the owner may do: removing it would give the owner back the right to change
    // the permissions
    REQUIRE(grantRead(installation(), WinCreatorOwnerRightsSid, NO_INHERITANCE));

    CHECK_FALSE(InstallFolderAcl::canReset(nativePath(installation())));
    CHECK_FALSE(InstallFolderAcl::reset(nativePath(installation())));
    CHECK(hasExplicitInheritableEntry(installation(), WinRestrictedCodeSid));
}

TEST_CASE("InstallFolderAcl::isInProgramData() recognises ProgramData and what it holds")
{
    const QString programData(qEnvironmentVariable("ProgramData"));
    if (programData.isEmpty())
    {
        SKIP("Not set: ProgramData");
    }
    CHECK(InstallFolderAcl::isInProgramData(nativePath(programData)));

    // A folder directly in ProgramData, as all-users installations are, where any user may create
    // one, and a folder below it
    QTemporaryDir inside(programData + QLatin1String("/InstallFolderAclTests-XXXXXX"));
    if (!inside.isValid())
    {
        SKIP("Unable to create a folder in ProgramData");
    }
    REQUIRE(QDir(inside.path()).mkpath(QLatin1String("below")));
    CHECK(InstallFolderAcl::isInProgramData(nativePath(inside.path())));
    CHECK(InstallFolderAcl::isInProgramData(nativePath(inside.filePath(QLatin1String("below")))));
    // Another spelling of the same folder
    CHECK(InstallFolderAcl::isInProgramData(
        nativePath(inside.path().toUpper() + QLatin1String("\\."))));

    QTemporaryDir outside;
    REQUIRE(outside.isValid());
    if (InstallFolderAcl::isInProgramData(nativePath(outside.path())))
    {
        SKIP("The temporary folder is inside ProgramData");
    }
    // A folder that cannot be opened counts as inside
    CHECK(
        InstallFolderAcl::isInProgramData(nativePath(outside.filePath(QLatin1String("missing")))));

    // A link that leads into ProgramData counts as inside
    const QString junction(outside.filePath(QLatin1String("linked")));
    if (QProcess::execute(QLatin1String("cmd"),
                          {QLatin1String("/c"),
                           QLatin1String("mklink"),
                           QLatin1String("/J"),
                           QDir::toNativeSeparators(junction),
                           QDir::toNativeSeparators(inside.path())}) != 0)
    {
        SKIP("Unable to create a junction");
    }
    const bool linkedInside(InstallFolderAcl::isInProgramData(nativePath(junction)));
    // Removes the junction only, before QTemporaryDir cleans up
    QDir().rmdir(junction);
    CHECK(linkedInside);
}

TEST_CASE("InstallFolderAcl::reset() refuses an all-users installation")
{
    const QString programData(qEnvironmentVariable("ProgramData"));
    if (programData.isEmpty())
    {
        SKIP("Not set: ProgramData");
    }
    // The same installation in the temporary folder and where all-users installations live
    InstallFolderAclTests perUser;
    InstallFolderAclTests allUsers(programData);

    CHECK(InstallFolderAcl::canReset(nativePath(perUser.installation())));
    CHECK(InstallFolderAcl::isInProgramData(nativePath(allUsers.installation())));
    CHECK_FALSE(InstallFolderAcl::canReset(nativePath(allUsers.installation())));
    CHECK_FALSE(InstallFolderAcl::reset(nativePath(allUsers.installation())));
    CHECK(ownEntryCount(allUsers.installation()) == 2);
}

TEST_CASE_METHOD(InstallFolderAclTests,
                 "InstallFolderAcl::reset() refuses a link to an installation folder")
{
    const QString junction(path(QLatin1String("linked")));
    // mklink /J needs no privilege, unlike a symbolic link
    if (QProcess::execute(QLatin1String("cmd"),
                          {QLatin1String("/c"),
                           QLatin1String("mklink"),
                           QLatin1String("/J"),
                           QDir::toNativeSeparators(junction),
                           QDir::toNativeSeparators(installation())}) != 0)
    {
        SKIP("Unable to create a junction");
    }

    const bool canReset(InstallFolderAcl::canReset(nativePath(junction)));
    const bool reset(InstallFolderAcl::reset(nativePath(junction)));
    // Removes the junction only, before QTemporaryDir cleans up
    QDir().rmdir(junction);

    CHECK_FALSE(canReset);
    CHECK_FALSE(reset);
    CHECK(hasExplicitInheritableEntry(installation(), WinRestrictedCodeSid));
}
#endif
