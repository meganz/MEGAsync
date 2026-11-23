#include "Platform.h"
#include "TestSingletons.h"
#ifdef Q_OS_WINDOWS
#include "WindowsFileAttributePath.h"
#endif
#ifdef Q_OS_LINUX
#include "PlatformImplementation.h"
#endif
#include <catch.hpp>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#ifdef Q_OS_WINDOWS
#include "WindowsAclTestUtils.h"
#else
#include <sys/stat.h>
#endif

class PlatformTests
{
public:
    PlatformTests()
    {
        ensurePlatformCreated();
        REQUIRE(mTempDir.isValid());
    }

protected:
    QString createFile(const QString& name) const
    {
        const QString filePath(path(name));
        QFile file(filePath);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.close();
        return filePath;
    }

    QString createFolder(const QString& name) const
    {
        QDir dir(mTempDir.path());
        REQUIRE(dir.mkpath(name));
        return dir.absoluteFilePath(name);
    }

    QString path(const QString& name) const
    {
        return mTempDir.filePath(name);
    }

    QString tempPath() const
    {
        return mTempDir.path();
    }

    // Only Windows stores a Hidden attribute, elsewhere hiding is a naming convention and
    // setHidden() has nothing to do
    static void checkIsHidden(const QString& itemPath)
    {
#ifdef Q_OS_WINDOWS
        CHECK(QFileInfo(itemPath).isHidden());
#else
        CHECK(QFileInfo::exists(itemPath));
#endif
    }

    // A restricted folder must stay fully usable by its owner: locking other users out is
    // pointless if the app can no longer read, write or traverse its own data
    static void checkOwnerOnly(const QString& folderPath)
    {
        const QFile::Permissions permissions(QFile::permissions(folderPath));
        CHECK(permissions.testFlag(QFile::ReadOwner));
        CHECK(permissions.testFlag(QFile::WriteOwner));
        CHECK(permissions.testFlag(QFile::ExeOwner));

        // Windows maps permissions onto ACLs, where these flags carry no meaning
#ifndef Q_OS_WINDOWS
        CHECK_FALSE(permissions.testFlag(QFile::ReadGroup));
        CHECK_FALSE(permissions.testFlag(QFile::WriteGroup));
        CHECK_FALSE(permissions.testFlag(QFile::ExeGroup));
        CHECK_FALSE(permissions.testFlag(QFile::ReadOther));
        CHECK_FALSE(permissions.testFlag(QFile::WriteOther));
        CHECK_FALSE(permissions.testFlag(QFile::ExeOther));
#endif
    }

private:
    QTemporaryDir mTempDir;
};

TEST_CASE_METHOD(PlatformTests, "setHidden() on a file")
{
    const auto filePath(createFile(QLatin1String("visible.txt")));

    CHECK(Platform::getInstance()->setHidden(filePath));

    // Hiding must not remove or replace the item
    CHECK(QFileInfo::exists(filePath));
    checkIsHidden(filePath);
}

TEST_CASE_METHOD(PlatformTests, "setHidden() on a folder")
{
    const auto folderPath(createFolder(QLatin1String("subfolder")));

    CHECK(Platform::getInstance()->setHidden(folderPath));

    CHECK(QFileInfo(folderPath).isDir());
    checkIsHidden(folderPath);
}

TEST_CASE_METHOD(PlatformTests, "setHidden() called twice")
{
    const auto filePath(createFile(QLatin1String("twice.txt")));

    CHECK(Platform::getInstance()->setHidden(filePath));

    // An already hidden item must report success instead of failing on the second call
    CHECK(Platform::getInstance()->setHidden(filePath));
    checkIsHidden(filePath);
}

TEST_CASE_METHOD(PlatformTests, "setHidden() keeps the other attributes")
{
    const auto filePath(createFile(QLatin1String("readonly.txt")));

    QFile file(filePath);
    REQUIRE(file.setPermissions(QFileDevice::ReadOwner));
    const bool wasWritable(QFileInfo(filePath).isWritable());

    CHECK(Platform::getInstance()->setHidden(filePath));

    // The attributes are combined, not replaced, so the read only state must be untouched
    CHECK(QFileInfo(filePath).isWritable() == wasWritable);
    CHECK(QFileInfo(filePath).isReadable());
    checkIsHidden(filePath);

    // Restore the permissions so QTemporaryDir can clean up
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

TEST_CASE_METHOD(PlatformTests, "setHidden() on a path that does not exist")
{
    const auto missingPath(path(QLatin1String("does_not_exist.txt")));
    REQUIRE_FALSE(QFileInfo::exists(missingPath));

#ifdef Q_OS_WINDOWS
    // The attribute cannot be applied, and callers rely on being told
    CHECK_FALSE(Platform::getInstance()->setHidden(missingPath));
#else
    // There is nothing to do on these platforms, so there is nothing that can fail
    CHECK(Platform::getInstance()->setHidden(missingPath));
#endif
}

TEST_CASE_METHOD(PlatformTests, "setHidden() on a long path with . and .. components")
{
    // Windows needs the \\?\ extended length prefix past its 260 character
    // MAX_PATH
    constexpr int MAX_PATH_LENGTH = 260;

    QDir dir(tempPath());
    const QString longComponent(80, QLatin1Char('d'));
    QString relativePath;
    while (dir.absolutePath().size() + relativePath.size() < MAX_PATH_LENGTH + 40)
    {
        relativePath += longComponent + QLatin1Char('/');
    }

    if (!dir.mkpath(relativePath + QLatin1String("parent")))
    {
        SKIP("The file system does not accept paths longer than MAX_PATH");
    }

    const QString filePath(dir.absoluteFilePath(relativePath + QLatin1String("deep.txt")));
    REQUIRE(filePath.size() > MAX_PATH_LENGTH);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
    {
        SKIP("The file system does not accept paths longer than MAX_PATH");
    }
    file.close();

    // Extended-length paths are not normalized by Win32, so exercise both code
    // paths together.
    const QString indirectPath(
        dir.absoluteFilePath(relativePath + QLatin1String("parent/../deep.txt")));
    REQUIRE(indirectPath.size() > MAX_PATH_LENGTH);

    CHECK(Platform::getInstance()->setHidden(indirectPath));
    checkIsHidden(filePath);

#ifdef Q_OS_WINDOWS
    QString extendedIndirectPath(QDir::toNativeSeparators(indirectPath));
    extendedIndirectPath.prepend(QLatin1String("\\\\?\\"));
    CHECK(Platform::getInstance()->setHidden(extendedIndirectPath));
#endif
}

TEST_CASE_METHOD(PlatformTests, "setHidden() on a path with . and .. components")
{
    createFolder(QLatin1String("parent"));
    const auto filePath(createFile(QLatin1String("target.txt")));

    // Windows does not resolve "." and ".." on extended length paths, so they have to be
    // normalised before the path is handed to the OS
    const QString indirectPath(path(QLatin1String("parent")) + QLatin1String("/../target.txt"));

    CHECK(Platform::getInstance()->setHidden(indirectPath));
    checkIsHidden(filePath);
}

TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() creates a restricted folder")
{
    const QString folderPath(path(QLatin1String("data")));
    QString errorMessage;

    CHECK(Platform::getInstance()->createFolderRestrictedToOwner(folderPath, &errorMessage));

    CHECK(QFileInfo(folderPath).isDir());
    CHECK(errorMessage.isEmpty());
    // The folder must be restricted from the moment it exists, never tightened afterwards
    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
    checkOwnerOnly(folderPath);
}

TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() creates the missing parents")
{
    const QString folderPath(path(QLatin1String("data/Mega Limited/MEGAsync")));
    QString errorMessage;

    CHECK(Platform::getInstance()->createFolderRestrictedToOwner(folderPath, &errorMessage));

    CHECK(QFileInfo(folderPath).isDir());
    CHECK(errorMessage.isEmpty());
    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
}

TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() on an existing folder")
{
    const QString folderPath(createFolder(QLatin1String("existing")));
    QString errorMessage;

    // Creating an existing folder is not a failure: it is reported as done, and the
    // startup enforcement is what brings an already existing folder back to owner only
    CHECK(Platform::getInstance()->createFolderRestrictedToOwner(folderPath, &errorMessage));
    CHECK(errorMessage.isEmpty());
    CHECK(QFileInfo(folderPath).isDir());
}

TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() reports a failure")
{
    // A file sitting where a parent folder should be cannot be turned into a folder
    const QString blocker(createFile(QLatin1String("blocker")));
    const QString folderPath(path(QLatin1String("blocker/child")));
    QString errorMessage;

    CHECK_FALSE(Platform::getInstance()->createFolderRestrictedToOwner(folderPath, &errorMessage));

    CHECK_FALSE(errorMessage.isEmpty());
    CHECK_FALSE(QFileInfo(folderPath).exists());
    CHECK(QFileInfo(blocker).isFile());
}

TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() without an error message")
{
    // The error message is optional: a caller that cannot report it may leave it out
    const QString blocker(createFile(QLatin1String("blocker")));

    CHECK_FALSE(
        Platform::getInstance()->createFolderRestrictedToOwner(path(QLatin1String("blocker/child")),
                                                               nullptr));
}

TEST_CASE_METHOD(PlatformTests, "restrictToOwner() closes an exposed folder")
{
    const QString folderPath(createFolder(QLatin1String("exposed")));

    // Created through QDir, so it carries the default umask permissions
#ifndef Q_OS_WINDOWS
    REQUIRE(QFile::setPermissions(folderPath,
                                  QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                                      QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther |
                                      QFile::ExeOther));
    REQUIRE_FALSE(Platform::getInstance()->isRestrictedToOwner(folderPath));
#endif

    CHECK(Platform::getInstance()->restrictToOwner(folderPath));

    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
}

TEST_CASE_METHOD(PlatformTests, "isRestrictedToOwner() on an already restricted folder")
{
    const QString folderPath(path(QLatin1String("restricted")));
    REQUIRE(Platform::getInstance()->createFolderRestrictedToOwner(folderPath, nullptr));

    // Reported as restricted, so callers know there is nothing to change and stay quiet
    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
}

TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() on a path taken by a file")
{
    const QString filePath(createFile(QLatin1String("taken")));
    QString errorMessage;

    CHECK_FALSE(Platform::getInstance()->createFolderRestrictedToOwner(filePath, &errorMessage));

    CHECK_FALSE(errorMessage.isEmpty());
    // The file must be left as it is, never replaced by the folder
    CHECK(QFileInfo(filePath).isFile());
}

TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() reuses the existing parents")
{
    // Only the last component is missing, so the existing parents are kept as they are
    const QString parentFolder(createFolder(QLatin1String("data/Mega Limited")));
    const QString folderPath(path(QLatin1String("data/Mega Limited/MEGAsync")));
    const QFile::Permissions parentPermissions(QFile::permissions(parentFolder));

    CHECK(Platform::getInstance()->createFolderRestrictedToOwner(folderPath, nullptr));

    CHECK(QFileInfo(folderPath).isDir());
    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
    // Parents are shared standard locations, so restricting the leaf must not touch them
    CHECK(QFile::permissions(parentFolder) == parentPermissions);
}

#ifndef Q_OS_WINDOWS
// The permissions of a new folder normally come from the umask, so these cases pin down
// that the owner-only mode is applied whatever the umask happens to be. Only Windows is
// excluded: there the base implementation relies on the inherited ACLs instead.
TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() ignores a permissive umask")
{
    const mode_t previousUmask(umask(0));

    const QString folderPath(path(QLatin1String("permissive")));
    const bool created(Platform::getInstance()->createFolderRestrictedToOwner(folderPath, nullptr));

    umask(previousUmask);

    CHECK(created);
    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
    checkOwnerOnly(folderPath);
}

TEST_CASE_METHOD(PlatformTests, "createFolderRestrictedToOwner() ignores a strict umask")
{
    // A umask can only remove permissions, so the owner bits have to survive it
    const mode_t previousUmask(umask(077));

    const QString folderPath(path(QLatin1String("strict")));
    const bool created(Platform::getInstance()->createFolderRestrictedToOwner(folderPath, nullptr));

    umask(previousUmask);

    CHECK(created);
    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
    checkOwnerOnly(folderPath);
}

TEST_CASE_METHOD(PlatformTests, "restrictToOwner() closes a folder open to the group only")
{
    const QString folderPath(createFolder(QLatin1String("group-readable")));
    REQUIRE(QFile::setPermissions(folderPath,
                                  QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                                      QFile::ReadGroup | QFile::ExeGroup));
    REQUIRE_FALSE(Platform::getInstance()->isRestrictedToOwner(folderPath));

    CHECK(Platform::getInstance()->restrictToOwner(folderPath));

    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
    checkOwnerOnly(folderPath);
}

TEST_CASE_METHOD(PlatformTests, "restrictToOwner() closes a folder open to the others only")
{
    const QString folderPath(createFolder(QLatin1String("other-writable")));
    REQUIRE(QFile::setPermissions(folderPath,
                                  QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                                      QFile::WriteOther));
    REQUIRE_FALSE(Platform::getInstance()->isRestrictedToOwner(folderPath));

    CHECK(Platform::getInstance()->restrictToOwner(folderPath));

    CHECK(Platform::getInstance()->isRestrictedToOwner(folderPath));
    checkOwnerOnly(folderPath);
}
#endif

#ifdef Q_OS_WINDOWS
TEST_CASE("Windows file-attribute paths preserve an extended prefix while cleaning")
{
    const QString longFolder(240, QLatin1Char('d'));
    const QString input(QLatin1String("\\\\?\\C:\\root\\") + longFolder +
                        QLatin1String("\\parent\\..\\file"));
    const QString expected(QLatin1String("\\\\?\\C:\\root\\") + longFolder +
                           QLatin1String("\\file"));

    CHECK(WindowsFileAttributePath::prepare(input) == expected);
}

TEST_CASE("Windows file-attribute paths convert long UNC paths")
{
    const QString longFolder(240, QLatin1Char('d'));
    const QString input(QLatin1String("\\\\server\\share\\") + longFolder +
                        QLatin1String("\\parent\\..\\file"));
    const QString expected(QLatin1String("\\\\?\\UNC\\server\\share\\") + longFolder +
                           QLatin1String("\\file"));

    CHECK(WindowsFileAttributePath::prepare(input) == expected);
}

TEST_CASE_METHOD(PlatformTests,
                 "inheritParentPermissions() gives a moved file its new folder's entries")
{
    using namespace WindowsAclTestUtils;
    const QString installation(createFolder(QLatin1String("installation")));
    createFolder(QLatin1String("update"));
    REQUIRE(grantRead(installation, WinRestrictedCodeSid, SUB_CONTAINERS_AND_OBJECTS_INHERIT));

    // The updaters install a file by moving it, which keeps its old permissions
    const QString downloaded(createFile(QLatin1String("update/ShellExtX64.dll")));
    const QString installed(path(QLatin1String("installation/ShellExtX64.dll")));
    REQUIRE(QFile::rename(downloaded, installed));
    REQUIRE(aceFlags(installed, WinRestrictedCodeSid).isEmpty());

    CHECK(Platform::getInstance()->inheritParentPermissions(installed));

    CHECK(hasInheritedEntry(installed, WinRestrictedCodeSid));
}

TEST_CASE_METHOD(PlatformTests,
                 "inheritParentPermissions() removes the entries a moved file brought along")
{
    using namespace WindowsAclTestUtils;
    createFolder(QLatin1String("installation"));
    createFolder(QLatin1String("update"));
    const QString downloaded(createFile(QLatin1String("update/ShellExtX64.dll")));
    REQUIRE(grantRead(downloaded, WinBuiltinGuestsSid, NO_INHERITANCE));
    const QString installed(path(QLatin1String("installation/ShellExtX64.dll")));
    REQUIRE(QFile::rename(downloaded, installed));
    REQUIRE(hasExplicitEntry(installed, WinBuiltinGuestsSid));

    CHECK(Platform::getInstance()->inheritParentPermissions(installed));

    // Only the inherited entries remain
    CHECK(aceFlags(installed, WinBuiltinGuestsSid).isEmpty());
}

TEST_CASE_METHOD(PlatformTests, "inheritParentPermissions() leaves the parent folder as it is")
{
    using namespace WindowsAclTestUtils;
    const QString installation(createFolder(QLatin1String("installation")));
    REQUIRE(grantRead(installation, WinRestrictedCodeSid, SUB_CONTAINERS_AND_OBJECTS_INHERIT));
    const QString installed(createFile(QLatin1String("installation/MEGAsync.exe")));

    CHECK(Platform::getInstance()->inheritParentPermissions(installed));

    // The folder keeps its own inheritable entries
    CHECK(hasExplicitInheritableEntry(installation, WinRestrictedCodeSid));
}

TEST_CASE_METHOD(PlatformTests, "inheritParentPermissions() on a path that does not exist")
{
    CHECK_FALSE(
        Platform::getInstance()->inheritParentPermissions(path(QLatin1String("missing.dll"))));
}

TEST_CASE_METHOD(PlatformTests,
                 "Permission changes refuse a junction at the path instead of reaching its target")
{
    using namespace WindowsAclTestUtils;
    // User data elsewhere, with an entry of its own that a reset through the link would remove
    const QString userData(createFolder(QLatin1String("user-data")));
    REQUIRE(grantRead(userData, WinBuiltinGuestsSid, SUB_CONTAINERS_AND_OBJECTS_INHERIT));
    createFolder(QLatin1String("installation"));

    // A junction that appeared in the installation after the repair looked at the path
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

    const bool reset(Platform::getInstance()->inheritParentPermissions(junction));
    const bool shared(Platform::getInstance()->makePubliclyReadable(junction));
    // Removes the junction only, before QTemporaryDir cleans up
    QDir().rmdir(junction);

    CHECK_FALSE(reset);
    CHECK_FALSE(shared);
    CHECK(hasExplicitInheritableEntry(userData, WinBuiltinGuestsSid));
    CHECK_FALSE(hasExplicitEntry(userData, WinBuiltinUsersSid));
}

namespace
{
// Whether the key can be opened for reading, in the given registry view
bool registryKeyExists(HKEY root, const wchar_t* subKey, REGSAM view)
{
    HKEY key(nullptr);
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ | view, &key) != ERROR_SUCCESS)
    {
        return false;
    }
    RegCloseKey(key);
    return true;
}
}

TEST_CASE("registeredInstallationFolders() only reads the registry")
{
    ensurePlatformCreated();
    // The installer's uninstaller entries, which may or may not exist on this machine
    const wchar_t* const uninstallKey(
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\MEGAsync");
    const bool userKey(registryKeyExists(HKEY_CURRENT_USER, uninstallKey, 0));
    const bool machineKey32(registryKeyExists(HKEY_LOCAL_MACHINE, uninstallKey, KEY_WOW64_32KEY));
    const bool machineKey64(registryKeyExists(HKEY_LOCAL_MACHINE, uninstallKey, KEY_WOW64_64KEY));

    const QStringList folders(Platform::getInstance()->registeredInstallationFolders());

    // A missing key is not created
    CHECK(registryKeyExists(HKEY_CURRENT_USER, uninstallKey, 0) == userKey);
    CHECK(registryKeyExists(HKEY_LOCAL_MACHINE, uninstallKey, KEY_WOW64_32KEY) == machineKey32);
    CHECK(registryKeyExists(HKEY_LOCAL_MACHINE, uninstallKey, KEY_WOW64_64KEY) == machineKey64);
    // At most one folder per existing key
    CHECK(folders.size() <= int(userKey) + int(machineKey32) + int(machineKey64));
    for (const QString& folder: folders)
    {
        INFO(folder.toStdString());
        CHECK(QDir::isAbsolutePath(folder));
        CHECK_FALSE(folder.contains(QLatin1Char('"')));
    }
}

TEST_CASE("defaultPerUserInstallationFolder() is where the per-user installers install")
{
    ensurePlatformCreated();
    const QString localAppData(qEnvironmentVariable("LOCALAPPDATA"));
    REQUIRE_FALSE(localAppData.isEmpty());

    const QString folder(Platform::getInstance()->defaultPerUserInstallationFolder());

    INFO(folder.toStdString());
    CHECK(QDir::isAbsolutePath(folder));
    CHECK(
        QDir::cleanPath(folder).compare(QDir::cleanPath(localAppData + QLatin1String("/MEGAsync")),
                                        Qt::CaseInsensitive) == 0);
}
#endif

#ifdef Q_OS_LINUX
// GNOME Shell writes captures to $XDG_PICTURES_DIR/<"Screenshots" as the desktop
// language spells it>. Listing only the English name meant a Spanish or Italian
// desktop never had its capture folder watched, so the feature silently did
// nothing there. The exact spelling depends on the locale the test process runs
// under, so these check the contract rather than one language's word.
TEST_CASE_METHOD(PlatformTests, "getScreenshotsLocation() lists the GNOME capture folder")
{
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QStringList directories = Platform::getInstance()->getScreenshotsLocation();

    // The Pictures root and the English folder stay: KDE and older GNOME
    // releases write there, whatever the language.
    CHECK(directories.contains(pictures));
    CHECK(directories.contains(pictures + QLatin1String("/Screenshots")));

    // The GNOME folder is listed under Pictures, in the current language's
    // spelling. In a C or English locale it coincides with the entry above;
    // the detector de-duplicates, so the list may legitimately repeat it.
    const QString gnomeFolder = PlatformImplementation::gnomeCaptureFolderName();
    CHECK_FALSE(gnomeFolder.isEmpty());
    CHECK_FALSE(gnomeFolder.contains(QLatin1Char('/')));
    CHECK(directories.contains(pictures + QLatin1Char('/') + gnomeFolder));

    // Nothing outside Pictures: the detector refuses the home directory and
    // the Pictures root is already the widest folder it is asked to watch.
    for (const QString& directory: directories)
    {
        INFO("capture folder must live under Pictures: " << directory.toStdString());
        CHECK(directory.startsWith(pictures));
    }
}
#endif
