#include <QtGlobal>

#ifdef Q_OS_WINDOWS
#include "platform/win/wintoastlib.h"
#include <catch.hpp>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QTemporaryDir>

using namespace WinToastLib;

namespace
{
const std::wstring APP_ID(L"MegaLimited.MEGAsync");

// Start Menu shortcuts in a temporary folder: one for this user and one for all users, as
// WinToast looks for them, made read-only where a shortcut for all users is
class ShellLinkTests
{
public:
    ShellLinkTests()
    {
        // S_FALSE or RPC_E_CHANGED_MODE when this thread already initialized it
        mUninitialize = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        REQUIRE(mTempDir.isValid());
    }

    ~ShellLinkTests()
    {
        // Read-only shortcuts would stop QTemporaryDir from removing the folder
        for (const QFileInfo& info: QDir(mTempDir.path()).entryInfoList(QDir::Files))
        {
            SetFileAttributesW(
                QDir::toNativeSeparators(info.absoluteFilePath()).toStdWString().c_str(),
                FILE_ATTRIBUTE_NORMAL);
        }
        if (mUninitialize)
        {
            CoUninitialize();
        }
    }

protected:
    std::wstring path(const QString& name) const
    {
        return QDir::toNativeSeparators(mTempDir.filePath(name)).toStdWString();
    }

    // A shortcut to notepad, with the identity when one is given
    std::wstring createShortcut(const QString& name,
                                const std::wstring& appId = std::wstring()) const
    {
        const std::wstring link(path(name));
        ComPtr<IShellLinkW> shellLink;
        REQUIRE(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,
                                           nullptr,
                                           CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&shellLink))));
        REQUIRE(SUCCEEDED(shellLink->SetPath(target().c_str())));
        ComPtr<IPersistFile> persistFile;
        REQUIRE(SUCCEEDED(shellLink.As(&persistFile)));
        REQUIRE(SUCCEEDED(persistFile->Save(link.c_str(), TRUE)));
        if (!appId.empty())
        {
            REQUIRE(SUCCEEDED(setShellLinkAppUserModelId(link, appId)));
        }
        return link;
    }

    static void makeReadOnly(const std::wstring& link)
    {
        REQUIRE(SetFileAttributesW(link.c_str(), FILE_ATTRIBUTE_READONLY));
    }

    static std::wstring target()
    {
        wchar_t windows[MAX_PATH] = {0};
        GetWindowsDirectoryW(windows, MAX_PATH);
        return std::wstring(windows) + L"\\notepad.exe";
    }

    static std::wstring targetOf(const std::wstring& link)
    {
        ComPtr<IShellLinkW> shellLink;
        ComPtr<IPersistFile> persistFile;
        wchar_t linkTarget[MAX_PATH] = {0};
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink,
                                       nullptr,
                                       CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&shellLink))) &&
            SUCCEEDED(shellLink.As(&persistFile)) &&
            SUCCEEDED(persistFile->Load(link.c_str(), STGM_READ)))
        {
            shellLink->GetPath(linkTarget, MAX_PATH, nullptr, 0);
        }
        return linkTarget;
    }

    static QByteArray contentOf(const std::wstring& link)
    {
        QFile file(QString::fromStdWString(link));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

private:
    QTemporaryDir mTempDir;
    bool mUninitialize = false;
};
}

TEST_CASE_METHOD(ShellLinkTests, "checkShellLink() reads a shortcut this user may not change")
{
    const std::wstring link(createShortcut(QLatin1String("all-users.lnk"), APP_ID));
    makeReadOnly(link);
    // As for other users a shortcut for all users: it cannot be opened to be written
    REQUIRE(FAILED(setShellLinkAppUserModelId(link, APP_ID)));

    CHECK(checkShellLink(link, APP_ID) == ShellLinkCheck::Matches);
}

TEST_CASE_METHOD(ShellLinkTests, "checkShellLink() tells a missing or another identity apart")
{
    CHECK(checkShellLink(createShortcut(QLatin1String("plain.lnk")), APP_ID) ==
          ShellLinkCheck::OtherId);
    CHECK(checkShellLink(createShortcut(QLatin1String("other.lnk"), L"Other.App"), APP_ID) ==
          ShellLinkCheck::OtherId);
    CHECK(checkShellLink(path(QLatin1String("missing.lnk")), APP_ID) == ShellLinkCheck::NotFound);
    CHECK(checkShellLink(path(QLatin1String("missing-folder/MEGAsync.lnk")), APP_ID) ==
          ShellLinkCheck::NotFound);

    // Not a shortcut
    QFile notLink(QString::fromStdWString(path(QLatin1String("not-a-link.lnk"))));
    REQUIRE(notLink.open(QIODevice::WriteOnly));
    notLink.write("text");
    notLink.close();
    HRESULT error(S_OK);
    CHECK(checkShellLink(path(QLatin1String("not-a-link.lnk")), APP_ID, &error) ==
          ShellLinkCheck::Unreadable);
    CHECK(FAILED(error));
}

TEST_CASE_METHOD(ShellLinkTests,
                 "setShellLinkAppUserModelId() gives a shortcut the identity and keeps its target")
{
    const std::wstring link(createShortcut(QLatin1String("plain.lnk")));

    CHECK(SUCCEEDED(setShellLinkAppUserModelId(link, APP_ID)));

    CHECK(checkShellLink(link, APP_ID) == ShellLinkCheck::Matches);
    CHECK(_wcsicmp(targetOf(link).c_str(), target().c_str()) == 0);
}

TEST_CASE_METHOD(ShellLinkTests,
                 "resolveShellLink() accepts a valid shortcut for all users without changing it")
{
    const std::wstring allUsers(createShortcut(QLatin1String("all-users.lnk"), APP_ID));
    makeReadOnly(allUsers);
    const QByteArray before(contentOf(allUsers));

    const ShellLinkResolution link(
        resolveShellLink({path(QLatin1String("this-user.lnk")), allUsers}, APP_ID));

    CHECK(link.outcome == ShellLinkResolution::Outcome::Valid);
    CHECK(link.path == allUsers);
    CHECK(contentOf(allUsers) == before);
}

TEST_CASE_METHOD(ShellLinkTests,
                 "resolveShellLink() prefers a shortcut with the identity to one without")
{
    const std::wstring thisUser(createShortcut(QLatin1String("this-user.lnk")));
    makeReadOnly(thisUser);
    const std::wstring allUsers(createShortcut(QLatin1String("all-users.lnk"), APP_ID));

    const ShellLinkResolution link(resolveShellLink({thisUser, allUsers}, APP_ID));

    CHECK(link.outcome == ShellLinkResolution::Outcome::Valid);
    CHECK(link.path == allUsers);
    CHECK(checkShellLink(thisUser, APP_ID) == ShellLinkCheck::OtherId);
}

TEST_CASE_METHOD(ShellLinkTests,
                 "resolveShellLink() gives the identity to a shortcut this user may change")
{
    const std::wstring thisUser(createShortcut(QLatin1String("this-user.lnk"), L"Other.App"));
    const std::wstring allUsers(createShortcut(QLatin1String("all-users.lnk")));
    makeReadOnly(allUsers);

    const ShellLinkResolution link(resolveShellLink({thisUser, allUsers}, APP_ID));

    CHECK(link.outcome == ShellLinkResolution::Outcome::Repaired);
    CHECK(link.path == thisUser);
    CHECK(checkShellLink(thisUser, APP_ID) == ShellLinkCheck::Matches);
}

TEST_CASE_METHOD(
    ShellLinkTests,
    "resolveShellLink() reports a shortcut without the identity that it may not change")
{
    const std::wstring allUsers(createShortcut(QLatin1String("all-users.lnk")));
    makeReadOnly(allUsers);
    const QByteArray before(contentOf(allUsers));

    const ShellLinkResolution link(
        resolveShellLink({path(QLatin1String("this-user.lnk")), allUsers}, APP_ID));

    CHECK(link.outcome == ShellLinkResolution::Outcome::NotRepairable);
    CHECK(link.path == allUsers);
    CHECK(FAILED(link.error));
    CHECK(contentOf(allUsers) == before);
}

TEST_CASE_METHOD(ShellLinkTests, "resolveShellLink() reports when there is no shortcut")
{
    const ShellLinkResolution link(resolveShellLink({path(QLatin1String("this-user.lnk")),
                                                     path(QLatin1String("all-users.lnk")),
                                                     std::wstring()},
                                                    APP_ID));

    CHECK(link.outcome == ShellLinkResolution::Outcome::NotFound);
    CHECK(link.path.empty());
}
#endif
