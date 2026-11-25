#include "PlatformImplementation.h"

#include "DesktopManager.h"
#include "RecursiveShellNotifier.h"
#include "RegistryHiveReader.h"
#include "ShellDispatcherPipe.h"
#include "SnippingToolSettings.h"
#include "ThemeManager.h"
#include "ThreadedQueueShellNotifier.h"
#include "WinAPIShell.h"
#include "WindowsFileAttributePath.h"
#include "WinShellDispatcherTask.h"
#include "WinTrayReceiver.h"
#include <AccCtrl.h>
#include <Aclapi.h>
#include <Sddl.h>
#include <Shlobj.h>
#include <Shlwapi.h>

#include <private/qguiapplication_p.h>
#include <QHostInfo>
#include <QOperatingSystemVersion>
#include <QScreen>
#include <QSettings>

#include <comdef.h>
#include <dpapi.h>
#include <dwmapi.h>
#include <memory>
#include <shellapi.h>
#include <taskschd.h>
#include <tchar.h>
#include <time.h>
#include <tlhelp32.h>
#include <wincred.h>

#ifdef _MSC_VER
#pragma warning(disable: 4996)
#endif

using namespace std;
using namespace mega;

namespace
{
enum class StartupApprovedState : BYTE
{
    ENABLED_BY_DEFAULT = 0x00,
    ENABLED_BY_USER = 0x02,
    DISABLED_BY_USER = 0x03,
    ENABLED_BY_SYSTEM = 0x06,
};

constexpr HRESULT kTaskFolderAlreadyExists =
    static_cast<HRESULT>(HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS));

// How often the screenshots location is asked for again while it cannot be
// watched or resolved (see getScreenshotsLocation()). Slow on purpose: the
// lock that defers it lasts for as long as the Snipping Tool runs.
constexpr int SCREENSHOTS_LOCATION_RETRY_MS = 30000;

// Opens a file or folder to read and change its permissions. A link at `nativePath` (junction,
// symbolic link, mount point) is refused, not followed: the change can then never reach an
// item outside the folder being repaired, even one that replaced the path after the caller
// looked at it. INVALID_HANDLE_VALUE when the item cannot be opened for that or is a link.
HANDLE openForPermissionChange(const std::wstring& nativePath)
{
    const HANDLE handle = CreateFileW(nativePath.c_str(),
                                      READ_CONTROL | WRITE_DAC | FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr,
                                      OPEN_EXISTING,
                                      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                                      nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return handle;
    }

    FILE_ATTRIBUTE_TAG_INFO tagInfo{};
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &tagInfo, sizeof(tagInfo)) ||
        (tagInfo.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        CloseHandle(handle);
        return INVALID_HANDLE_VALUE;
    }
    return handle;
}

// Right after the Snipping Tool exits, the hive it held is released within
// moments, though not always by the time the exit is signalled. Asked again at
// this pace for a few seconds before falling back to the slow retry.
constexpr int SCREENSHOTS_LOCATION_FAST_RETRY_MS = 500;
constexpr int SCREENSHOTS_LOCATION_FAST_RETRIES = 10;
}
bool WindowsPlatform_exiting = false;
static const QString NotAllowedDefaultFactoryBiosName = QString::fromUtf8("To be filled by O.E.M.");
static const QLatin1String kWindowsCurrentUserRegRoot("HKEY_CURRENT_USER");
static const QLatin1String kWindowsLocalMachineRegRoot("HKEY_LOCAL_MACHINE");
static const QLatin1String
    kWindowsUninstallRegSubKey("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\MEGAsync");

void PlatformImplementation::initialize(int, char *[])
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    auto baseNotifier = std::make_shared<WindowsApiShellNotifier>();
    mSyncFileNotifier = std::make_shared<ThreadedQueueShellNotifier>(baseNotifier);
    mShellNotifier = std::make_shared<ThreadedQueueShellNotifier>(
                std::make_shared<RecursiveShellNotifier>(baseNotifier)
                );

    // In order to show dialogs when the application is inactive (for example, from the webclient)
    // Note: QNativeInterface::Private::QWindowsApplication is a private Qt interface with no
    // binary/source compatibility guarantee, so re-verify it still exists/behaves the same when
    // bumping the Qt version.
    using QWindowsApplication = QNativeInterface::Private::QWindowsApplication;
    if (auto* winApp = qGuiApp->nativeInterface<QWindowsApplication>())
    {
        winApp->setWindowActivationBehavior(QWindowsApplication::AlwaysActivateWindow);
    }

    watcher = new WinThemeWatcher(this);

    startThemeMonitor();
}

void PlatformImplementation::prepareForSync()
{
    (void)Preferences::instance();

    QProcess p;
    p.start(QString::fromUtf8("net"), QStringList() << QString::fromUtf8("use"));
    p.waitForFinished(2000);

    QString output = QString::fromUtf8(p.readAllStandardOutput().constData());
    QString e = QString::fromUtf8(p.readAllStandardError().constData());
    if (e.size())
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, "Error for \"net use\" command:");
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, e.toUtf8().constData());
    }

    QStringList data = output.split(QString::fromUtf8("\n"));
    if (data.size() > 1)
    {
        for (int i = 1; i < data.size(); i++)
        {
            QString drive = data.at(i).trimmed();
            if (drive.size() && drive.contains(QChar::fromLatin1(':')))
            {
                int index = drive.indexOf(QString::fromUtf8(":"));
                if (index >= 2 && drive[index - 2] == QChar::fromLatin1(' '))
                {
                    drive = drive.mid(index - 1);
                    QStringList parts = drive.split(QString::fromUtf8(" "), Qt::SkipEmptyParts);
                    if (parts.size() >= 2 && parts.at(1).startsWith(QString::fromUtf8("\\")))
                    {
                        QString driveName = parts.at(0);
                        QString networkName = parts.at(1);
                        MegaApi::log(MegaApi::LOG_LEVEL_INFO, QString::fromUtf8("Network drive detected: %1 (%2)")
                                    .arg(networkName, driveName).toUtf8().constData());

                        QStringList localFolders = SyncInfo::instance()->getLocalFolders(SyncInfo::AllHandledSyncTypes);
                        for (int i = 0; i < localFolders.size(); i++)
                        {
                            QString localFolder = localFolders.at(i);
                            MegaApi::log(MegaApi::LOG_LEVEL_INFO, QString::fromUtf8("Checking local synced folder: %1").arg(localFolder).toUtf8().constData());
                            if (localFolder.startsWith(driveName) || localFolder.startsWith(networkName))
                            {
                                MegaApi::log(MegaApi::LOG_LEVEL_INFO, QString::fromUtf8("Automatically mounting network drive")
                                             .toUtf8().constData());

                                QProcess p;
                                QString command = QString::fromUtf8("net");
                                p.start(command,
                                        QStringList() << QString::fromUtf8("use") << driveName
                                                      << networkName);
                                p.waitForFinished(2000);
                                QString output = QString::fromUtf8(p.readAllStandardOutput().constData());
                                QString e = QString::fromUtf8(p.readAllStandardError().constData());
                                MegaApi::log(MegaApi::LOG_LEVEL_INFO, QString::fromUtf8("Output for \"%1\" command:").arg(command).toUtf8().constData());
                                MegaApi::log(MegaApi::LOG_LEVEL_INFO, output.toUtf8().constData());
                                if (e.size())
                                {
                                    MegaApi::log(MegaApi::LOG_LEVEL_INFO, QString::fromUtf8("Error for \"%1\" command:").arg(command).toUtf8().constData());
                                    MegaApi::log(MegaApi::LOG_LEVEL_ERROR, e.toUtf8().constData());
                                }
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
}

bool PlatformImplementation::enableTrayIcon(QString executable)
{
    HRESULT hr;
    ITrayNotify *m_ITrayNotify = nullptr;
    ITrayNotifyNew *m_ITrayNotifyNew = nullptr;

    hr = CoCreateInstance (
          __uuidof (TrayNotify),
          NULL,
          CLSCTX_LOCAL_SERVER,
          __uuidof (ITrayNotify),
          (PVOID *) &m_ITrayNotify);
    if (hr != S_OK)
    {
        hr = CoCreateInstance (
          __uuidof (TrayNotify),
          NULL,
          CLSCTX_LOCAL_SERVER,
          __uuidof (ITrayNotifyNew),
          (PVOID *) &m_ITrayNotifyNew);
        if (hr != S_OK)
        {
            return false;
        }
    }

    WinTrayReceiver *receiver = NULL;
    if (m_ITrayNotify)
    {
        receiver = new WinTrayReceiver(m_ITrayNotify, executable);
    }
    else
    {
        receiver = new WinTrayReceiver(m_ITrayNotifyNew, executable);
    }

    hr = receiver->start();
    if (hr != S_OK)
    {
        return false;
    }

    return true;
}

/*
 * This implementation only works in Windows 11, there is not alternative way afaik
 * to do the same on Windows 10.
 */
void PlatformImplementation::unHideTrayIcon()
{
    auto preferences = Preferences::instance();

    if (!preferences->isOneTimeActionUserDone(Preferences::ONE_TIME_ACTION_UNHIDE_TRAY_ICON))
    {
        const auto registryPath =
            QString::fromUtf8("HKEY_CURRENT_USER\\Control Panel\\NotifyIconSettings");
        QSettings settings(registryPath, QSettings::NativeFormat);

        const auto& trayIconAppProperties = settings.childGroups();
        for (const auto& child: trayIconAppProperties)
        {
            QSettings trayIconAppConfig(registryPath + QString::fromUtf8("\\") + child,
                                        QSettings::NativeFormat);
            auto executablePath = trayIconAppConfig.value(QString::fromUtf8("ExecutablePath"));
            if (!executablePath.isNull() && executablePath.isValid())
            {
                auto regPath = QDir::toNativeSeparators(executablePath.toString());
                auto execPath = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());

                if (regPath == execPath)
                {
                    trayIconAppConfig.setValue(QString::fromUtf8("IsPromoted"), 1);
                    preferences->setOneTimeActionUserDone(
                        Preferences::ONE_TIME_ACTION_UNHIDE_TRAY_ICON,
                        true);
                }
            }
        }
    }
}

void PlatformImplementation::pinOnTaskbar()
{
    auto preferences = Preferences::instance();
    const auto megaApi = static_cast<MegaApplication*>(qApp)->getMegaApi();

    if (megaApi->isLoggedIn() &&
        !preferences->isOneTimeActionUserDone(Preferences::ONE_TIME_ACTION_REQUEST_PIN_TASKBAR))
    {
        preferences->setOneTimeActionUserDone(Preferences::ONE_TIME_ACTION_REQUEST_PIN_TASKBAR,
                                              true);
        DesktopManager::requestPinToTaskBarAsync();
    }
}

std::string PlatformImplementation::toLocalEncodedPath(const QString& path) const
{
    // We put an utf16 encoded QString in a std::string (1 wchar -> 2 chars)
    // That's what the Mega SDK expects.
    auto data = reinterpret_cast<const char*>(path.utf16());
    return {data, data + path.size() * sizeof(wchar_t)};
}

QString PlatformImplementation::getArchUpdateString() const
{
    QString platformPath;
#ifdef _WIN64
    platformPath = QLatin1String("wsync64");
#else
    platformPath = QLatin1String("wsync");
#endif
    return platformPath;
}

void PlatformImplementation::notifyItemChange(const QString& path, int)
{
    notifyItemChange(path, mShellNotifier);
}

void PlatformImplementation::notifySyncFileChange(std::string *localPath, int)
{
    notifyItemChange(QString::fromStdString(*localPath), mSyncFileNotifier);
}

void PlatformImplementation::notifyItemChange(const QString& localPath, std::shared_ptr<AbstractShellNotifier> notifier)
{
    if (!localPath.isEmpty())
    {
        notifier->notify(localPath);
    }
}

//From http://msdn.microsoft.com/en-us/library/windows/desktop/bb776891.aspx
HRESULT PlatformImplementation::CreateLink(LPCWSTR lpszPathObj, LPCWSTR lpszPathLink, LPCWSTR lpszDesc,
                                 LPCWSTR pszIconfile, int iIconindex)
{
    HRESULT hres;
    IShellLink* psl;

    // Get a pointer to the IShellLink interface. It is assumed that CoInitialize
    // has already been called.
    hres = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLink, (LPVOID*)&psl);
    if (SUCCEEDED(hres))
    {
        IPersistFile* ppf;

        // Set the path to the shortcut target and add the description.
        psl->SetPath(lpszPathObj);
        psl->SetDescription(lpszDesc);
        if (pszIconfile)
        {
            psl->SetIconLocation(pszIconfile, iIconindex);
        }

        // Query IShellLink for the IPersistFile interface, used for saving the
        // shortcut in persistent storage.
        hres = psl->QueryInterface(IID_IPersistFile, (LPVOID*)&ppf);

        if (SUCCEEDED(hres))
        {
            // Save the link by calling IPersistFile::Save.
            hres = ppf->Save(lpszPathLink, TRUE);
            ppf->Release();
        }
        psl->Release();
    }
    return hres;
}

DWORD MEGARegDeleteKeyEx(HKEY hKey, LPCWSTR lpSubKey, REGSAM samDesired, DWORD Reserved)
{
    typedef DWORD (WINAPI *RegDeleteKeyExWPtr)(HKEY hKey,
                                                     LPCWSTR lpSubKey,
                                                     REGSAM samDesired,
                                                     DWORD Reserved);

    RegDeleteKeyExWPtr RegDeleteKeyExWFunc;
    HMODULE hMod = GetModuleHandleW(L"advapi32.dll");
    if (!hMod || !(RegDeleteKeyExWFunc = (RegDeleteKeyExWPtr)GetProcAddress(hMod, "RegDeleteKeyExW")))
    {
        std::cout << L"PATH A : " << lpSubKey << std::endl;
        return RegDeleteKey(hKey, lpSubKey);
    }

    std::cout << L"PATH B : " << lpSubKey << std::endl;
    return RegDeleteKeyExWFunc(hKey, lpSubKey, samDesired, Reserved);
}

bool DeleteRegKey(HKEY key, LPTSTR subkey, REGSAM samDesired)
{
    TCHAR keyPath[MAX_PATH];
    DWORD maxSize;
    HKEY hKey;

    LONG result = MEGARegDeleteKeyEx(key, subkey, samDesired, 0);
    if (result == ERROR_SUCCESS)
    {
        return true;
    }

    result = RegOpenKeyEx(key, subkey, 0, samDesired | KEY_READ, &hKey);
    if (result != ERROR_SUCCESS)
    {
        return (result == ERROR_FILE_NOT_FOUND);
    }

    size_t len =  _tcslen(subkey);
    if (!len || len >= (MAX_PATH - 1) || _tcscpy_s(keyPath, MAX_PATH, subkey))
    {
        RegCloseKey(hKey);
        return false;
    }

    LPTSTR endPos = keyPath + len - 1;
    if (*(endPos++) != TEXT('\\'))
    {
        *(endPos++) =  TEXT('\\');
        *endPos =  TEXT('\0');
        len++;
    }

    do
    {
        maxSize = DWORD(MAX_PATH - len);
    } while (RegEnumKeyEx(hKey, 0, endPos, &maxSize, NULL, NULL, NULL, NULL) == ERROR_SUCCESS
             && DeleteRegKey(key, keyPath, samDesired));

    RegCloseKey(hKey);
    return (MEGARegDeleteKeyEx(key, subkey, samDesired, 0) == ERROR_SUCCESS);
}

bool DeleteRegValue(HKEY key, LPTSTR subkey, LPTSTR value, REGSAM samDesired)
{
    HKEY hKey;
    LONG result = RegOpenKeyEx(key, subkey, 0, samDesired | KEY_SET_VALUE, &hKey);
    if (result != ERROR_SUCCESS)
    {
        return (result == ERROR_FILE_NOT_FOUND);
    }

    result = RegDeleteValue(hKey, value);
    RegCloseKey(hKey);
    return (result == ERROR_SUCCESS);
}

bool SetRegistryKeyAndValue(HKEY hkey, PCWSTR subkey, DWORD dwType,
                            PCWSTR valuename, const BYTE *pszData, DWORD cbData,
                            REGSAM samDesired)
{
    HRESULT hr;
    HKEY hKey = NULL;
    hr = HRESULT_FROM_WIN32(RegCreateKeyEx(hkey, subkey, 0, NULL,
                                           REG_OPTION_NON_VOLATILE,
                                           KEY_WRITE | samDesired,
                                           NULL, &hKey, NULL));
    if (!SUCCEEDED(hr))
    {
        return false;
    }

    hr = HRESULT_FROM_WIN32(RegSetValueEx(hKey, valuename, 0, dwType, pszData, cbData));
    RegCloseKey(hKey);
    return SUCCEEDED(hr);
}

typedef BOOL (WINAPI *LPFN_ISWOW64PROCESS) (HANDLE, PBOOL);
LPFN_ISWOW64PROCESS fnIsWow64Process;

BOOL IsWow64()
{
    BOOL bIsWow64 = TRUE;
    fnIsWow64Process = (LPFN_ISWOW64PROCESS) GetProcAddress(
        GetModuleHandle(TEXT("kernel32")),"IsWow64Process");
    if (fnIsWow64Process)
    {
        fnIsWow64Process(GetCurrentProcess(),&bIsWow64);
    }
    return bIsWow64;
}

bool CheckLeftPaneIcon(wchar_t *path, bool remove)
{
    HKEY hKey = NULL;
    LONG result = RegOpenKeyEx(HKEY_CURRENT_USER,
                               L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace",
                               0, KEY_READ | KEY_ENUMERATE_SUB_KEYS, &hKey);
    if (result != ERROR_SUCCESS)
    {
        return false;
    }

    DWORD retCode = ERROR_SUCCESS;
    WCHAR uuid[MAX_PATH];
    DWORD uuidlen = sizeof(uuid);

    for (int i = 0; retCode == ERROR_SUCCESS; i++)
    {
        uuidlen = sizeof(uuid);
        uuid[0] = '\0';
        retCode = RegEnumKeyEx(hKey, i, uuid, &uuidlen, NULL, NULL, NULL, NULL);
        if (retCode == ERROR_SUCCESS)
        {
            HKEY hSubKey;
            TCHAR subKeyPath[MAX_PATH];
            swprintf_s(subKeyPath, MAX_PATH, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\%s", uuid);
            result = RegOpenKeyEx(HKEY_CURRENT_USER, subKeyPath, 0, KEY_READ, &hSubKey);
            if (result != ERROR_SUCCESS)
            {
                continue;
            }

            DWORD type;
            TCHAR value[MAX_PATH];
            DWORD valuelen = sizeof(value);
            result = RegQueryValueEx(hSubKey, L"", NULL, &type, (LPBYTE)value, &valuelen);
            RegCloseKey(hSubKey);
            if (result != ERROR_SUCCESS || type != REG_SZ || valuelen != 10 || memcmp(value, L"MEGA", 10))
            {
                continue;
            }

            if (path)
            {
                bool found = false;

                swprintf_s(subKeyPath, MAX_PATH, L"Software\\Classes\\CLSID\\%s\\Instance\\InitPropertyBag", uuid);
                result = RegOpenKeyEx(HKEY_CURRENT_USER, subKeyPath, 0, KEY_READ, &hSubKey);
                if (result == ERROR_SUCCESS)
                {
                    valuelen = sizeof(value);
                    result = RegQueryValueEx(hSubKey, L"TargetFolderPath", NULL, &type, (LPBYTE)value, &valuelen);
                    RegCloseKey(hSubKey);
                    if (result == ERROR_SUCCESS && type == REG_EXPAND_SZ && !_wcsicmp(value, path))
                    {
                        found = true;
                    }
                }

                if (!found)
                {
                    swprintf_s(subKeyPath, MAX_PATH, L"Software\\Classes\\CLSID\\%s\\Instance\\InitPropertyBag", uuid);
                    result = RegOpenKeyEx(HKEY_CURRENT_USER, subKeyPath, 0, KEY_WOW64_64KEY | KEY_READ, &hSubKey);
                    if (result == ERROR_SUCCESS)
                    {
                        valuelen = sizeof(value);
                        result = RegQueryValueEx(hSubKey, L"TargetFolderPath", NULL, &type, (LPBYTE)value, &valuelen);
                        RegCloseKey(hSubKey);
                        if (result == ERROR_SUCCESS && type == REG_EXPAND_SZ && !_wcsicmp(value, path))
                        {
                            found = true;
                        }
                    }
                }

                if (!found)
                {
                    continue;
                }
            }

            if (remove)
            {
                wchar_t buffer[MAX_PATH];
                swprintf_s(buffer, MAX_PATH, L"Software\\Classes\\CLSID\\%s", uuid);

                if (IsWow64())
                {
                    DeleteRegKey(HKEY_CURRENT_USER, buffer, KEY_WOW64_64KEY);
                }
                DeleteRegKey(HKEY_CURRENT_USER, buffer, 0);

                DeleteRegValue(HKEY_CURRENT_USER,
                               (LPTSTR)L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel",
                               uuid, 0);
                swprintf_s(buffer, MAX_PATH, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\%s", uuid);
                DeleteRegKey(HKEY_CURRENT_USER, buffer, 0);
            }
            RegCloseKey(hKey);
            return true;
        }
    }
    RegCloseKey(hKey);
    return false;
}

void PlatformImplementation::startThemeMonitor()
{
    QObject::connect(watcher,
                     &WinThemeWatcher::systemThemeChanged,
                     this,
                     &PlatformImplementation::themeChanged);
}

Preferences::SystemColorScheme PlatformImplementation::getCurrentThemeAppearance() const
{
    return watcher->getCurrentTheme();
}

void PlatformImplementation::applyCurrentThemeOnCurrentDialogFrame(QWindow* window)
{
    if (window != nullptr)
    {
        auto* hwnd = reinterpret_cast<HWND>(window->winId());
        static int applyFrameThemeTimeOut = 5;
        QTimer::singleShot(applyFrameThemeTimeOut,
                           [hwnd]()
                           {
                               const auto appSheme =
                                   ThemeManager::instance()->getCurrentColorScheme();
                               const DWORD darkMode =
                                   appSheme == Preferences::ThemeAppeareance::DARK ? 1 : 0;
                               DwmSetWindowAttribute(hwnd,
                                                     DWMWA_USE_IMMERSIVE_DARK_MODE,
                                                     &darkMode,
                                                     sizeof(darkMode));
                           });
    }
}

namespace
{

void raiseHwndToForeground(HWND hwnd)
{
    if (hwnd == nullptr)
    {
        return;
    }

    // When the foreground process is not MEGAsync (typically the browser, since the download
    // request comes from the webclient), Windows blocks SetForegroundWindow and only flashes
    // the taskbar button. Qt5 used to force the activation; Qt6 no longer does. Attaching our
    // input queue to the current foreground thread makes Windows treat the call as coming from
    // the active app, so the foreground change is allowed.
    // Not if the foreground app is not responding: with the input queues attached, the calls
    // below would wait for it, freezing our GUI thread. The plain calls are still made, and at
    // worst only flash the taskbar button.
    const HWND foregroundWindow = GetForegroundWindow();
    const DWORD foregroundThread = GetWindowThreadProcessId(foregroundWindow, nullptr);
    const DWORD currentThread = GetCurrentThreadId();
    const bool attached = foregroundThread != 0 && foregroundThread != currentThread &&
                          !IsHungAppWindow(foregroundWindow) &&
                          AttachThreadInput(currentThread, foregroundThread, TRUE);

    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);

    if (attached)
    {
        AttachThreadInput(currentThread, foregroundThread, FALSE);
    }
}

} // namespace

void PlatformImplementation::raiseToForeground(QWidget* widget)
{
    if (widget == nullptr)
    {
        return;
    }

    raiseHwndToForeground(reinterpret_cast<HWND>(widget->winId()));
}

void PlatformImplementation::raiseToForeground(QWindow* window)
{
    if (window == nullptr)
    {
        return;
    }

    raiseHwndToForeground(reinterpret_cast<HWND>(window->winId()));
}

void PlatformImplementation::setRenderingBackend() const
{
    // No Qt::AA_ShareOpenGLContexts: it only matters when Qt Quick renders with OpenGL (Direct3D 11
    // by default here), and it makes Qt create an OpenGL context at every start, which loads the
    // OpenGL driver, or opengl32sw.dll where there is none.
    auto qtOpengl = qEnvironmentVariable("QT_OPENGL");
    if (!qtOpengl.isEmpty())
    {
        MegaApi::log(MegaApi::LOG_LEVEL_INFO,
                     QString::fromUtf8("Using system QT_OPENGL value: %1")
                         .arg(qtOpengl)
                         .toUtf8()
                         .constData());
    }
}

void PlatformImplementation::removeSyncFromLeftPane(QString syncPath)
{
    CheckLeftPaneIcon(syncPath.toStdWString().data(), true);
}

void PlatformImplementation::addSyncToLeftPane(QString syncPath, QString syncName, QString uuid)
{
    DWORD value;
    QString sValue;
    QString key = QString::fromUtf8("Software\\Classes\\CLSID\\%1").arg(uuid);
    REGSAM samDesired = 0;
    int it = 1;

    if (IsWow64())
    {
        samDesired = KEY_WOW64_64KEY;
        it++;
    }

    for (int i = 0; i < it; i++)
    {
        sValue = syncName;
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)key.utf16(),
                               REG_SZ, L"", (const BYTE *)sValue.utf16(), sValue.size() * 2,
                               samDesired);

        sValue = MegaApplication::applicationFilePath();
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)(key + QString::fromUtf8("\\DefaultIcon")).utf16(),
                               REG_EXPAND_SZ, L"", (const BYTE *)sValue.utf16(), sValue.size() * 2,
                               samDesired);

        value = 0x1;
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)key.utf16(),
                               REG_DWORD, L"System.IsPinnedToNameSpaceTree", (const BYTE *)&value, sizeof(DWORD),
                               samDesired);

        value = 0x42;
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)key.utf16(),
                               REG_DWORD, L"SortOrderIndex", (const BYTE *)&value, sizeof(DWORD),
                               samDesired);

        sValue = QString::fromUtf8("%systemroot%\\system32\\shell32.dll");
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)(key + QString::fromUtf8("\\InProcServer32")).utf16(),
                               REG_EXPAND_SZ, L"", (const BYTE *)sValue.utf16(), sValue.size() * 2,
                               samDesired);

        sValue = QString::fromUtf8("{0E5AAE11-A475-4c5b-AB00-C66DE400274E}");
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)(key + QString::fromUtf8("\\Instance")).utf16(),
                               REG_SZ, L"CLSID", (const BYTE *)sValue.utf16(), sValue.size() * 2,
                               samDesired);

        value = 0x10;
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)(key + QString::fromUtf8("\\Instance\\InitPropertyBag")).utf16(),
                               REG_DWORD, L"Attributes", (const BYTE *)&value, sizeof(DWORD),
                               samDesired);

        sValue = QDir::toNativeSeparators(syncPath);
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)(key + QString::fromUtf8("\\Instance\\InitPropertyBag")).utf16(),
                               REG_EXPAND_SZ, L"TargetFolderPath", (const BYTE *)sValue.utf16(), sValue.size() * 2,
                               samDesired);

        value = 0x28;
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)(key + QString::fromUtf8("\\ShellFolder")).utf16(),
                               REG_DWORD, L"FolderValueFlags", (const BYTE *)&value, sizeof(DWORD),
                               samDesired);

        value = 0xF080004D;
        SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR)(key + QString::fromUtf8("\\ShellFolder")).utf16(),
                               REG_DWORD, L"Attributes", (const BYTE *)&value, sizeof(DWORD),
                               samDesired);

        samDesired = 0;
    }

    sValue = QString::fromUtf8("MEGA");
    SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR) QString::fromUtf8("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\%1").arg(uuid).utf16(),
                           REG_SZ, L"", (const BYTE *)sValue.utf16(), sValue.size() * 2,
                           samDesired);

    value = 0x1;
    SetRegistryKeyAndValue(HKEY_CURRENT_USER, (LPTSTR) QString::fromUtf8("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel").utf16(),
                           REG_DWORD, (LPTSTR)uuid.utf16(), (const BYTE *)&value, sizeof(DWORD),
                           samDesired);
}

void PlatformImplementation::removeSyncFromLeftPane(QString, QString, QString uuid)
{
    REGSAM samDesired = 0;
    int it = 1;

    if (IsWow64())
    {
        samDesired = KEY_WOW64_64KEY;
        it++;
    }

    QString key = QString::fromUtf8("Software\\Classes\\CLSID\\%1").arg(uuid);
    for (int i = 0; i < it; i++)
    {
        DeleteRegKey(HKEY_CURRENT_USER, (LPTSTR)key.utf16(), samDesired);
        samDesired = 0;
    }

    key = QString::fromUtf8("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\%1").arg(uuid);
    DeleteRegKey(HKEY_CURRENT_USER, (LPTSTR)key.utf16(), 0);

    key = QString::fromUtf8("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel");
    DeleteRegValue(HKEY_CURRENT_USER, (LPTSTR)key.utf16(), (LPTSTR)uuid.utf16(), 0);
}

void PlatformImplementation::removeAllSyncsFromLeftPane()
{
    bool deleted = true;
    while (deleted)
    {
        deleted &= CheckLeftPaneIcon(NULL, true);
    }
}

void PlatformImplementation::disableContextMenu(bool isDisabled)
{
    // Set a reg entry that will be read by the extension
    // No entry means that the context menu is enabled.
    static auto kRegPath =
        QString::fromLatin1("HKEY_CURRENT_USER\\Software\\%1\\%2")
            .arg(QCoreApplication::organizationName(), QCoreApplication::applicationName());
    static auto kValueName = QString::fromLatin1("ShellExtensionDisabled"); // DWORD 0/1

    QSettings appRegistryEntry(kRegPath, QSettings::NativeFormat);

    if (isDisabled)
    {
        appRegistryEntry.setValue(kValueName, 1);
    }
    else
    {
        appRegistryEntry.remove(kValueName);
    }
    appRegistryEntry.sync();
    if (appRegistryEntry.status() == QSettings::NoError)
    {
        MegaApi::log(MegaApi::LOG_LEVEL_INFO, "ShellExt context menu toggle: success");
    }
    else
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR,
                     QString::fromLatin1("ShellExt context menu toggle: error %1")
                         .arg(appRegistryEntry.status())
                         .toUtf8()
                         .constData());
    }
}

bool PlatformImplementation::makePubliclyReadable(const QString& fileName)
{
    const std::wstring nativePath(WindowsFileAttributePath::prepare(fileName).toStdWString());
    const HANDLE handle = openForPermissionChange(nativePath);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    bool result = false;
    PACL pOldDACL = NULL, pNewDACL = NULL;
    PSECURITY_DESCRIPTOR pSD = NULL;
    DWORD sidSize = SECURITY_MAX_SID_SIZE;
    EXPLICIT_ACCESS ea;

    ZeroMemory(&ea, sizeof(EXPLICIT_ACCESS));
    ea.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
    ea.grfAccessMode = GRANT_ACCESS;
    ea.grfInheritance = NO_INHERITANCE;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    if ((GetSecurityInfo(handle,
                         SE_FILE_OBJECT,
                         DACL_SECURITY_INFORMATION,
                         NULL,
                         NULL,
                         &pOldDACL,
                         NULL,
                         &pSD) == ERROR_SUCCESS) &&
        (ea.Trustee.ptstrName = (LPWSTR)LocalAlloc(LMEM_FIXED, sidSize)) &&
        CreateWellKnownSid(WinBuiltinUsersSid, NULL, ea.Trustee.ptstrName, &sidSize) &&
        (SetEntriesInAcl(1, &ea, pOldDACL, &pNewDACL) == ERROR_SUCCESS) &&
        (SetSecurityInfo(handle,
                         SE_FILE_OBJECT,
                         DACL_SECURITY_INFORMATION,
                         NULL,
                         NULL,
                         pNewDACL,
                         NULL) == ERROR_SUCCESS))
    {
        result = true;
    }

    if (ea.Trustee.ptstrName != NULL)
    {
        LocalFree(ea.Trustee.ptstrName);
    }
    if(pSD != NULL)
    {
        LocalFree((HLOCAL) pSD);
    }
    if(pNewDACL != NULL)
    {
        LocalFree((HLOCAL) pNewDACL);
    }
    CloseHandle(handle);
    return result;
}

bool PlatformImplementation::inheritParentPermissions(const QString& path)
{
    // Empty and unprotected: only the entries inherited from the parent remain
    ACL emptyAcl;
    if (!InitializeAcl(&emptyAcl, sizeof(emptyAcl), ACL_REVISION))
    {
        return false;
    }

    const std::wstring nativePath(WindowsFileAttributePath::prepare(path).toStdWString());
    const HANDLE handle = openForPermissionChange(nativePath);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    const bool reset =
        SetSecurityInfo(handle,
                        SE_FILE_OBJECT,
                        DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                        nullptr,
                        nullptr,
                        &emptyAcl,
                        nullptr) == ERROR_SUCCESS;
    CloseHandle(handle);
    return reset;
}

QStringList PlatformImplementation::registeredInstallationFolders()
{
    // The installer writes UninstallString as "<installation>\<uninstaller>": under the user's
    // key for a per-user installation, under the machine's for an all-users one. It is a 32-bit
    // program, so on 64-bit Windows the machine's entry lives in the 32-bit view: both are read.
    // RegGetValueW only reads: QSettings would create the key where it is missing.
    const std::wstring subKey(QString(kWindowsUninstallRegSubKey).toStdWString());
    QStringList folders;
    const auto addFolderOf = [&folders, &subKey](HKEY root, DWORD view)
    {
        const DWORD flags = RRF_RT_REG_SZ | view;
        DWORD size = 0;
        if (RegGetValueW(root,
                         subKey.c_str(),
                         L"UninstallString",
                         flags,
                         nullptr,
                         nullptr,
                         &size) != ERROR_SUCCESS ||
            size < sizeof(wchar_t))
        {
            return;
        }
        std::wstring value(size / sizeof(wchar_t), L'\0');
        if (RegGetValueW(root,
                         subKey.c_str(),
                         L"UninstallString",
                         flags,
                         nullptr,
                         value.data(),
                         &size) != ERROR_SUCCESS)
        {
            return;
        }
        // Up to the terminator, which the size includes
        value.resize(wcsnlen(value.c_str(), value.size()));

        QString uninstaller(QString::fromStdWString(value));
        uninstaller.remove(QLatin1Char('"'));
        if (!uninstaller.isEmpty())
        {
            folders.append(QFileInfo(uninstaller).absolutePath());
        }
    };
    addFolderOf(HKEY_CURRENT_USER, 0);
    addFolderOf(HKEY_LOCAL_MACHINE, RRF_SUBKEY_WOW6432KEY);
    addFolderOf(HKEY_LOCAL_MACHINE, RRF_SUBKEY_WOW6464KEY);
    return folders;
}

QString PlatformImplementation::defaultPerUserInstallationFolder()
{
    // As the installers build it: the local application data folder, then MEGAsync
    wchar_t localAppData[MAX_PATH + 1] = {};
    if (!SHGetSpecialFolderPathW(nullptr, localAppData, CSIDL_LOCAL_APPDATA, FALSE))
    {
        return QString();
    }
    return QDir::fromNativeSeparators(QString::fromWCharArray(localAppData)) +
           QLatin1String("/MEGAsync");
}

bool PlatformImplementation::setHidden(const QString& path)
{
    const QString nativePath(WindowsFileAttributePath::prepare(path));

    const auto nativePathPtr(reinterpret_cast<LPCWSTR>(nativePath.utf16()));
    const DWORD attributes(GetFileAttributesW(nativePathPtr));
    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        return false;
    }

    if (attributes & FILE_ATTRIBUTE_HIDDEN)
    {
        return true;
    }

    return SetFileAttributesW(nativePathPtr, attributes | FILE_ATTRIBUTE_HIDDEN) != FALSE;
}

bool PlatformImplementation::isRestrictedToOwner(const QString& /*path*/)
{
    // The per-user data location (%LOCALAPPDATA%) already denies access to other users
    // through the ACLs it inherits, so there is nothing to check.
    return true;
}

bool PlatformImplementation::restrictToOwner(const QString& /*path*/)
{
    // Nothing to do, see isRestrictedToOwner(). Overridden so the POSIX owner-only
    // permissions of the base implementation are never applied to an ACL-governed path.
    return true;
}

void PlatformImplementation::updateDisplayVersionAfterAutoUpdate(int versionCode, bool isPublic)
{
    const int major = versionCode / 10000;
    const int minor = (versionCode / 100) % 100;
    const int micro = versionCode % 100;
    const QString displayVersion = QString::fromLatin1("%1.%2.%3").arg(major).arg(minor).arg(micro);
    const auto& registryRoot = isPublic ? kWindowsLocalMachineRegRoot : kWindowsCurrentUserRegRoot;
    const QString registryPath =
        QString::fromLatin1("%1\\%2").arg(registryRoot, kWindowsUninstallRegSubKey);
    const auto settingsFormat = isPublic ? QSettings::Registry32Format : QSettings::NativeFormat;
    const HKEY hkeyRoot = isPublic ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;

    HKEY uninstallKey = nullptr;
    const auto openResult =
        RegOpenKeyExW(hkeyRoot,
                      reinterpret_cast<LPCWSTR>(QString(kWindowsUninstallRegSubKey).utf16()),
                      0,
                      KEY_READ,
                      &uninstallKey);
    if (openResult != ERROR_SUCCESS)
    {
        MegaApi::log(
            MegaApi::LOG_LEVEL_INFO,
            QString::fromUtf8(
                "Skipping uninstall DisplayVersion update because registry key %1 does not exist")
                .arg(registryPath)
                .toUtf8()
                .constData());
        return;
    }

    RegCloseKey(uninstallKey);

    QSettings uninstallEntry(registryPath, settingsFormat);
    uninstallEntry.setValue(QLatin1String("DisplayVersion"), displayVersion);
    uninstallEntry.sync();

    if (uninstallEntry.status() != QSettings::NoError)
    {
        MegaApi::log(MegaApi::LOG_LEVEL_WARNING,
                     QString::fromUtf8("Unable to update uninstall DisplayVersion at %1 to %2")
                         .arg(registryPath, displayVersion)
                         .toUtf8()
                         .constData());
        return;
    }

    MegaApi::log(MegaApi::LOG_LEVEL_INFO,
                 QString::fromUtf8("Updated uninstall DisplayVersion at %1 to %2")
                     .arg(registryPath, displayVersion)
                     .toUtf8()
                     .constData());
}

void PlatformImplementation::streamWithApp(const QString &app, const QString &url)
{
    if (isTraditionalApp(app))
    {
        QProcess::startDetached(app, QStringList{ url });
    }
    else
    {
        QString command = buildWindowsModernAppCommand(app);
        auto fullCommand = QString::fromLatin1("cmd.exe /c start \"%1\" %2").arg(command, url);
        std::system(fullCommand.toUtf8().constData()); // QProcess::start doesn't work
    }
}

bool PlatformImplementation::startOnStartup(bool value)
{
    WCHAR path[MAX_PATH];
    HRESULT res = SHGetFolderPathW(NULL, CSIDL_STARTUP, NULL, 0, path);
    if (res != S_OK)
    {
        return false;
    }
    QString startupPath = QString::fromWCharArray(path);
    QString shortcutPath = startupPath + QString::fromLatin1("\\MEGAsync.lnk");

    HKEY folderKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\St"
                      L"artupFolder",
                      0,
                      KEY_WRITE,
                      &folderKey) == ERROR_SUCCESS)
    {
        QString shortcutName = QFileInfo(shortcutPath).fileName();
        BYTE data[12] = {0};
        if (value)
        {
            data[0] = static_cast<BYTE>(StartupApprovedState::ENABLED_BY_USER);
        }
        else
        {
            data[0] = static_cast<BYTE>(StartupApprovedState::DISABLED_BY_USER);
        }
        RegSetValueExW(folderKey, (LPCWSTR)shortcutName.utf16(), 0, REG_BINARY, data, sizeof(data));
        RegCloseKey(folderKey);
    }

    if (value)
    {
        if (QFile(shortcutPath).exists())
        {
            return true;
        }

        WCHAR wDescription[] = L"Start MEGAsync";
        WCHAR* wStartupPath = (WCHAR*)shortcutPath.utf16();
        QString exec = MegaApplication::applicationFilePath();
        exec = QDir::toNativeSeparators(exec);
        WCHAR* wExecPath = (WCHAR*)exec.utf16();
        res = CreateLink(wExecPath, wStartupPath, wDescription);

        if (res != S_OK)
        {
            return false;
        }
    }
    return true;
}

bool PlatformImplementation::isStartOnStartupActive()
{
    WCHAR path[MAX_PATH];
    HRESULT res = SHGetFolderPathW(NULL, CSIDL_STARTUP, NULL, 0, path);
    if (res != S_OK)
    {
        return false;
    }
    QString startupPath = QString::fromWCharArray(path);
    QString shortcutPath = startupPath + QString::fromLatin1("\\MEGAsync.lnk");
    // First check if shortcut exists
    if (!QFileInfo(shortcutPath).exists())
    {
        return false;
    }
    // Then check registry status
    bool isEnabled = true;
    HKEY folderKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\St"
                      L"artupFolder",
                      0,
                      KEY_READ,
                      &folderKey) == ERROR_SUCCESS)
    {
        BYTE data[12] = {0};
        DWORD dataSize = sizeof(data);
        QString shortcutName = QFileInfo(shortcutPath).fileName();

        if (RegQueryValueExW(folderKey,
                             (LPCWSTR)shortcutName.utf16(),
                             NULL,
                             NULL,
                             data,
                             &dataSize) == ERROR_SUCCESS)
        {
            StartupApprovedState currentState = static_cast<StartupApprovedState>(data[0]);
            isEnabled = (currentState == StartupApprovedState::ENABLED_BY_USER ||
                         currentState == StartupApprovedState::ENABLED_BY_SYSTEM ||
                         currentState == StartupApprovedState::ENABLED_BY_DEFAULT);
        }
        RegCloseKey(folderKey);
    }
    return isEnabled;
}

bool PlatformImplementation::showInFolder(QString pathIn)
{
    if (!QFile(pathIn).exists())
    {
        return false;
    }

    return QProcess::startDetached(QString::fromLatin1("explorer.exe"), QStringList{QString::fromLatin1("/select"),
                                                                                    QString::fromLatin1(","),
                                                                                    QDir::toNativeSeparators(QDir(pathIn).canonicalPath())});
}

// Serve the legacy pipe during the transition; retire once telemetry shows it is
// unused (SNC-6808).
namespace
{
constexpr bool kServeLegacyShellPipe = true;
}

void PlatformImplementation::startShellDispatcher(MegaApplication *receiver)
{
    if (shellDispatcherTask)
    {
        return;
    }

    // Scoped pipe is mandatory: fail closed rather than fall back to an unscoped
    // name (SNC-6808).
    const std::wstring scopedName = ShellDispatcherPipe::name();
    if (scopedName.empty())
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR,
                     "Shell dispatcher: could not determine the per-user pipe name. "
                     "Shell integration is disabled.");
        return;
    }

    shellDispatcherTask = new WinShellDispatcherTask(receiver, scopedName, false /* bestEffort */);
    shellDispatcherTask->start();

    // Also serve the legacy name (best-effort, same hardening) for old DLLs still
    // loaded in Explorer, until it restarts.
    if (kServeLegacyShellPipe && !legacyShellDispatcherTask)
    {
        legacyShellDispatcherTask = new WinShellDispatcherTask(receiver,
                                                               ShellDispatcherPipe::legacyName(),
                                                               true /* bestEffort */);
        legacyShellDispatcherTask->start();
    }
}

void PlatformImplementation::stopShellDispatcher()
{
    if (legacyShellDispatcherTask)
    {
        legacyShellDispatcherTask->exitTask();
        legacyShellDispatcherTask->wait();
        legacyShellDispatcherTask->deleteLater();
        legacyShellDispatcherTask = nullptr;
    }
    if (shellDispatcherTask)
    {
        shellDispatcherTask->exitTask();
        shellDispatcherTask->wait();
        shellDispatcherTask->deleteLater();
        shellDispatcherTask = nullptr;
    }
}

void PlatformImplementation::disconnectAccessibilityClients()
{
    // Qt's UI Automation bridge never calls UiaDisconnectAllProviders, so a UIA
    // client (screen reader, ShareX, ...) still holding element references while
    // the UI is torn down crashes inside UIAutomationCore (heap free on its
    // channel thread). Sever the connection before any window is destroyed, as
    // documented for UIA server shutdown. UiaDisconnectAllProviders may make COM
    // calls and pump messages, so this must not be called during window
    // destruction (see Chromium CL 7232383).
    // UIAutomationCore.dll is only loaded once a UIA client attaches, so resolve
    // dynamically: module absent means there is nothing to disconnect.
    using DisconnectAllProvidersFn = HRESULT(WINAPI*)();
    if (HMODULE uiaCore = GetModuleHandleW(L"UIAutomationCore.dll"))
    {
        if (auto disconnectAllProviders = reinterpret_cast<DisconnectAllProvidersFn>(
                GetProcAddress(uiaCore, "UiaDisconnectAllProviders")))
        {
            disconnectAllProviders();
        }
    }
}

void PlatformImplementation::syncFolderAdded(QString syncPath, QString syncName, QString syncID)
{
    if (syncPath.startsWith(QString::fromLatin1("\\\\?\\")))
    {
        syncPath = syncPath.mid(4);
    }

    if (!syncPath.size())
    {
        return;
    }

    QDir syncDir(syncPath);
    if (!syncDir.exists())
    {
        return;
    }

    if (!Preferences::instance()->leftPaneIconsDisabled())
    {
        addSyncToLeftPane(syncPath, syncName, syncID);
    }

    int iconIndex = 2; // Default to winXP.ico

    auto winVersion = QOperatingSystemVersion::current();
    auto win11 = QOperatingSystemVersion(QOperatingSystemVersion::Windows, 10, 0, 22000);
    //FIXME: once QT version update check if QOperatingSystemVersion Windows11 exist
    if (winVersion >= win11)
    {
        iconIndex = 4; // win11.ico
    }
    else if (winVersion >= QOperatingSystemVersion::Windows7)
    {
        iconIndex = 3; // win8.ico
    }


    QString infoTip = QCoreApplication::translate("WindowsPlatform", "MEGA synced folder");
    SHFOLDERCUSTOMSETTINGS fcs{};
    fcs.dwSize = sizeof(SHFOLDERCUSTOMSETTINGS);
    fcs.dwMask = FCSM_ICONFILE | FCSM_INFOTIP;
    fcs.pszIconFile = (LPWSTR)MegaApplication::applicationFilePath().utf16();
    fcs.iIconIndex = iconIndex;
    fcs.pszInfoTip = (LPWSTR)infoTip.utf16();
    SHGetSetFolderCustomSettings(&fcs, (LPCWSTR)syncPath.utf16(), FCS_FORCEWRITE);

    WCHAR path[MAX_PATH];
    HRESULT res = SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, 0, path);
    if (res != S_OK)
    {
        return;
    }

    QString linksPath = QString::fromWCharArray(path);
    linksPath += QString::fromLatin1("\\Links");
    QFileInfo info(linksPath);
    if (!info.isDir())
    {
        return;
    }

    QString linkPath = linksPath + QString::fromLatin1("\\") + syncName + QString::fromLatin1(".lnk");
    if (QFile(linkPath).exists())
    {
        return;
    }

    WCHAR wDescription[]=L"MEGAsync synchronized folder";
    linkPath = QDir::toNativeSeparators(linkPath);
    WCHAR *wLinkPath = (WCHAR *)linkPath.utf16();

    syncPath = QDir::toNativeSeparators(syncPath);
    WCHAR *wSyncPath = (WCHAR *)syncPath.utf16();

    QString exec = MegaApplication::applicationFilePath();
    exec = QDir::toNativeSeparators(exec);
    WCHAR *wExecPath = (WCHAR *)exec.utf16();
    res = CreateLink(wSyncPath, wLinkPath, wDescription, wExecPath);

    SHChangeNotify(SHCNE_CREATE, SHCNF_PATH | SHCNF_FLUSHNOWAIT, wLinkPath, NULL);

    WCHAR *wLinksPath = (WCHAR *)linksPath.utf16();
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATH | SHCNF_FLUSHNOWAIT, wLinksPath, NULL);
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATH | SHCNF_FLUSHNOWAIT, syncPath.utf16(), NULL);

    //Hide debris folder
    QString debrisPath = syncPath + QDir::separator() + QString::fromLatin1(MEGA_DEBRIS_FOLDER);
    setHidden(debrisPath);
}

void PlatformImplementation::syncFolderRemoved(QString syncPath, QString syncName, QString syncID)
{
    if (!syncPath.size())
    {
        return;
    }

    removeSyncFromLeftPane(syncPath, syncName, syncID);

    if (syncPath.startsWith(QString::fromLatin1("\\\\?\\")))
    {
        syncPath = syncPath.mid(4);
    }

    SHFOLDERCUSTOMSETTINGS fcs{};
    fcs.dwSize = sizeof(SHFOLDERCUSTOMSETTINGS);
    fcs.dwMask = FCSM_ICONFILE | FCSM_INFOTIP;
    SHGetSetFolderCustomSettings(&fcs, (LPCWSTR)syncPath.utf16(), FCS_FORCEWRITE);

    WCHAR path[MAX_PATH];
    HRESULT res = SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, 0, path);
    if (res != S_OK)
    {
        return;
    }

    QString linksPath = QString::fromWCharArray(path);
    linksPath += QString::fromLatin1("\\Links");
    QFileInfo info(linksPath);
    if (!info.isDir())
    {
        return;
    }

    QString linkPath = linksPath + QString::fromLatin1("\\") + syncName + QString::fromLatin1(".lnk");

    QFile::remove(linkPath);

    WCHAR *wLinkPath = (WCHAR *)linkPath.utf16();
    SHChangeNotify(SHCNE_DELETE, SHCNF_PATH | SHCNF_FLUSHNOWAIT, wLinkPath, NULL);

    WCHAR *wLinksPath = (WCHAR *)linksPath.utf16();
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATH | SHCNF_FLUSHNOWAIT, wLinksPath, NULL);
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATH | SHCNF_FLUSHNOWAIT, syncPath.utf16(), NULL);
}

void PlatformImplementation::notifyRestartSyncFolders()
{

}

void PlatformImplementation::notifyAllSyncFoldersAdded()
{

}

void PlatformImplementation::notifyAllSyncFoldersRemoved()
{

}

void PlatformImplementation::processSymLinks()
{

}

bool PlatformImplementation::loadThemeResource(const QString& theme)
{
    static QString currentTheme = QString();

    if (!currentTheme.isEmpty())
    {
        QResource::unregisterResource(currentTheme);
    }

    QStringList rccFiles = QStringList()
                           << QCoreApplication::applicationDirPath() +
                                  QString::fromUtf8("/Resources_common.rcc")
                           << QCoreApplication::applicationDirPath() +
                                  QString::fromUtf8("/Resources_qml.rcc")
                           << QCoreApplication::applicationDirPath() +
                                  QString::fromUtf8("/Resources_%1.rcc").arg(theme.toLower());

    bool allLoaded = loadRccResources(rccFiles);

    if (allLoaded)
    {
        currentTheme = QCoreApplication::applicationDirPath() +
                       QString::fromUtf8("/Resources_%1.rcc").arg(theme.toLower());
    }

    return allLoaded;
}

QByteArray PlatformImplementation::encrypt(QByteArray data, QByteArray key)
{
    DATA_BLOB dataIn;
    DATA_BLOB dataOut;
    DATA_BLOB entropy;

    dataIn.pbData = (BYTE *)data.constData();
    dataIn.cbData = data.size();
    entropy.pbData = (BYTE *)key.constData();
    entropy.cbData = key.size();

    if (!CryptProtectData(&dataIn, L"", &entropy, NULL, NULL, 0, &dataOut))
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error encrypting data: %1. data.size = %2, key.size = %3")
                     .arg(GetLastError()).arg(data.size()).arg(key.size()).toUtf8().constData());
        return data;
    }

    QByteArray result((const char *)dataOut.pbData, dataOut.cbData);
    LocalFree(dataOut.pbData);
    return result;
}

QByteArray PlatformImplementation::decrypt(QByteArray data, QByteArray key)
{
    DATA_BLOB dataIn;
    DATA_BLOB dataOut;
    DATA_BLOB entropy;

    dataIn.pbData = (BYTE *)data.constData();
    dataIn.cbData = data.size();
    entropy.pbData = (BYTE *)key.constData();
    entropy.cbData = key.size();

    if (!CryptUnprotectData(&dataIn, NULL, &entropy, NULL, NULL, 0, &dataOut))
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error decrypting data: %1. data.size = %2, key.size = %3")
                     .arg(GetLastError()).arg(data.size()).arg(key.size()).toUtf8().constData());
        return data;
    }

    QByteArray result((const char *)dataOut.pbData, dataOut.cbData);
    LocalFree(dataOut.pbData);
    return result;
}

QByteArray PlatformImplementation::getLocalStorageKey()
{
    HANDLE hToken = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken))
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error getting Local Storage key. At OpenProcessToken: %1")
                     .arg(GetLastError()).toUtf8().constData());
        return QByteArray();
    }

    DWORD dwBufferSize = 0;
    auto r = GetTokenInformation(hToken, TokenUser, NULL, 0, &dwBufferSize); //Note: return value can be ERROR_INSUFFICIENT_BUFFER in an otherwise succesful call (just getting size)
    if ((!r && GetLastError() != ERROR_INSUFFICIENT_BUFFER) || !dwBufferSize)
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error getting Local Storage key. At GetTokenInformation size retrieval: %1")
                     .arg(GetLastError()).toUtf8().constData());
        CloseHandle(hToken);
        return QByteArray();
    }

    PTOKEN_USER userToken = (PTOKEN_USER)new char[dwBufferSize];
    if (!GetTokenInformation(hToken, TokenUser, userToken, dwBufferSize, &dwBufferSize))
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error getting Local Storage key. At GetTokenInformation: %1")
                     .arg(GetLastError()).toUtf8().constData());
        CloseHandle(hToken);
        delete userToken;
        return QByteArray();
    }

    if (!IsValidSid(userToken->User.Sid))
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error getting Local Storage key. At IsValidSid: %1")
                     .arg(GetLastError()).toUtf8().constData());
        CloseHandle(hToken);
        delete userToken;
        return QByteArray();
    }

    DWORD dwLength = GetLengthSid(userToken->User.Sid);

    MegaApi::log(MegaApi::LOG_LEVEL_DEBUG, QString::fromUtf8("Getting Local Storage key. Sid length: %1")
                 .arg(dwLength).toUtf8().constData());

    QByteArray result((char *)userToken->User.Sid, dwLength);
    CloseHandle(hToken);
    delete userToken;
    return result;
}

QString PlatformImplementation::getDefaultOpenApp(QString extension)
{
    const QString extensionWithDot = QString::fromUtf8(".") + extension;

    const QString mimeType = findMimeType(extensionWithDot);
    if (!mimeType.startsWith(QString::fromUtf8("video")))
    {
        return QString();
    }

    const QString executableApp = findAssociatedExecutable(extensionWithDot);
    if (!executableApp.isEmpty())
    {
        return executableApp;
    }

    // SNC-3353
    // Films and TV app doesn't support streaming. In case this is the detected app,
    // Detecting it here will cause its call to use the browser for download instead.
    // Current behaviour is to fall back to Windows Media player Legacy, which is a
    // better option.
    // In case it is necessary to start detecting Windows modern app again,
    // just uncomment this code and it should work.
    /*
    const QString modernApp = findAssociatedModernApp(extensionWithDot);
    if (!modernApp.isEmpty())
    {
        return modernApp;
    }*/

    return getDefaultVideoPlayer();
}

void PlatformImplementation::enableDialogBlur(QDialog*)
{
    // this feature doesn't work well yet
    return;

#if 0
    bool win10 = false;
    HWND hWnd = (HWND)dialog->winId();
    dialog->setAttribute(Qt::WA_TranslucentBackground, true);
    dialog->setAttribute(Qt::WA_NoSystemBackground, true);

    const HINSTANCE hModule = LoadLibrary(TEXT("user32.dll"));
    if (hModule)
    {
        struct ACCENTPOLICY
        {
            int nAccentState;
            int nFlags;
            int nColor;
            int nAnimationId;
        };
        struct WINCOMPATTRDATA
        {
            int nAttribute;
            PVOID pData;
            ULONG ulDataSize;
        };
        typedef BOOL(WINAPI*pSetWindowCompositionAttribute)(HWND, WINCOMPATTRDATA*);
        const pSetWindowCompositionAttribute SetWindowCompositionAttribute = (pSetWindowCompositionAttribute)GetProcAddress(hModule, "SetWindowCompositionAttribute");
        if (SetWindowCompositionAttribute)
        {
            ACCENTPOLICY policy = { 3, 0, int(0xFFFFFFFF), 0 };
            WINCOMPATTRDATA data = { 19, &policy, sizeof(ACCENTPOLICY) };
            SetWindowCompositionAttribute(hWnd, &data);
            win10 = true;
        }
        FreeLibrary(hModule);
    }

    if (!win10)
    {
        QtWin::setCompositionEnabled(true);
        QtWin::extendFrameIntoClientArea(dialog, -1, -1, -1, -1);
        QtWin::enableBlurBehindWindow(dialog);
    }
#endif
}

LPTSTR PlatformImplementation::getCurrentSid()
{
    HANDLE hTok = NULL;
    LPBYTE buf = NULL;
    DWORD  dwSize = 0;
    LPTSTR stringSID = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hTok))
    {
        GetTokenInformation(hTok, TokenUser, NULL, 0, &dwSize);
        if (dwSize)
        {
            buf = (LPBYTE)LocalAlloc(LPTR, dwSize);
            if (GetTokenInformation(hTok, TokenUser, buf, dwSize, &dwSize))
            {
                ConvertSidToStringSid(((PTOKEN_USER)buf)->User.Sid, &stringSID);
            }
            LocalFree(buf);
        }
        CloseHandle(hTok);
    }
    return stringSID;
}

bool PlatformImplementation::registerUpdateJob()
{
    ITaskService *pService = NULL;
    ITaskFolder *pRootFolder = NULL;
    ITaskFolder *pMEGAFolder = NULL;
    ITaskDefinition *pTask = NULL;
    IRegistrationInfo *pRegInfo = NULL;
    IPrincipal *pPrincipal = NULL;
    ITaskSettings *pSettings = NULL;
    IIdleSettings *pIdleSettings = NULL;
    ITriggerCollection *pTriggerCollection = NULL;
    ITrigger *pTrigger = NULL;
    IDailyTrigger *pCalendarTrigger = NULL;
    IRepetitionPattern *pRepetitionPattern = NULL;
    IActionCollection *pActionCollection = NULL;
    IAction *pAction = NULL;
    IExecAction *pExecAction = NULL;
    IRegisteredTask *pRegisteredTask = NULL;
    time_t currentTime;
    struct tm* currentTimeInfo;
    WCHAR currentTimeString[128];
    _bstr_t taskBaseName = L"MEGAsync Update Task ";
    LPTSTR stringSID = NULL;
    bool success = false;

    stringSID = getCurrentSid();
    if (!stringSID)
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, "Unable to get the current SID");
        return false;
    }

    time(&currentTime);
    currentTimeInfo = localtime(&currentTime);
    wcsftime(currentTimeString, 128,  L"%Y-%m-%dT%H:%M:%S", currentTimeInfo);
    _bstr_t taskName = taskBaseName + stringSID;
    _bstr_t userId = stringSID;
    LocalFree(stringSID);
    QString MEGAupdaterPath = QDir::toNativeSeparators(QDir(MegaApplication::applicationDirPath()).filePath(QString::fromUtf8("MEGAupdater.exe")));

    HRESULT initializeSecurityResult = CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, 0, NULL);

    if ( (SUCCEEDED(initializeSecurityResult) || initializeSecurityResult == RPC_E_TOO_LATE /* already called */ )
            && SUCCEEDED(CoCreateInstance(CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, IID_ITaskService, (void**)&pService))
            && SUCCEEDED(pService->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t()))
            && SUCCEEDED(pService->GetFolder(_bstr_t( L"\\"), &pRootFolder)))
    {
        if (pRootFolder->CreateFolder(_bstr_t(L"MEGA"), _variant_t(L""), &pMEGAFolder) ==
            kTaskFolderAlreadyExists)
        {
            pRootFolder->GetFolder(_bstr_t(L"MEGA"), &pMEGAFolder);
        }

        if (pMEGAFolder
                && SUCCEEDED(pService->NewTask(0, &pTask))
                && SUCCEEDED(pTask->get_RegistrationInfo(&pRegInfo))
                && SUCCEEDED(pRegInfo->put_Author(_bstr_t(L"MEGA Limited")))
                && SUCCEEDED(pTask->get_Principal(&pPrincipal))
                && SUCCEEDED(pPrincipal->put_Id(_bstr_t(L"Principal1")))
                && SUCCEEDED(pPrincipal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN))
                && SUCCEEDED(pPrincipal->put_RunLevel(TASK_RUNLEVEL_LUA))
                && SUCCEEDED(pPrincipal->put_UserId(userId))
                && SUCCEEDED(pTask->get_Settings(&pSettings))
                && SUCCEEDED(pSettings->put_StartWhenAvailable(VARIANT_TRUE))
                && SUCCEEDED(pSettings->put_DisallowStartIfOnBatteries(VARIANT_FALSE))
                && SUCCEEDED(pSettings->get_IdleSettings(&pIdleSettings))
                && SUCCEEDED(pIdleSettings->put_StopOnIdleEnd(VARIANT_FALSE))
                && SUCCEEDED(pIdleSettings->put_RestartOnIdle(VARIANT_FALSE))
                && SUCCEEDED(pIdleSettings->put_WaitTimeout(_bstr_t()))
                && SUCCEEDED(pIdleSettings->put_IdleDuration(_bstr_t()))
                && SUCCEEDED(pTask->get_Triggers(&pTriggerCollection))
                && SUCCEEDED(pTriggerCollection->Create(TASK_TRIGGER_DAILY, &pTrigger))
                && SUCCEEDED(pTrigger->QueryInterface(IID_IDailyTrigger, (void**) &pCalendarTrigger))
                && SUCCEEDED(pCalendarTrigger->put_Id(_bstr_t(L"Trigger1")))
                && SUCCEEDED(pCalendarTrigger->put_DaysInterval(1))
                && SUCCEEDED(pCalendarTrigger->put_StartBoundary(_bstr_t(currentTimeString)))
                && SUCCEEDED(pCalendarTrigger->get_Repetition(&pRepetitionPattern))
                && SUCCEEDED(pRepetitionPattern->put_Duration(_bstr_t(L"P1D")))
                && SUCCEEDED(pRepetitionPattern->put_Interval(_bstr_t(L"PT2H")))
                && SUCCEEDED(pRepetitionPattern->put_StopAtDurationEnd(VARIANT_FALSE))
                && SUCCEEDED(pTask->get_Actions(&pActionCollection))
                && SUCCEEDED(pActionCollection->Create(TASK_ACTION_EXEC, &pAction))
                && SUCCEEDED(pAction->QueryInterface(IID_IExecAction, (void**)&pExecAction))
                && SUCCEEDED(pExecAction->put_Path(_bstr_t((wchar_t *)MEGAupdaterPath.utf16()))))
        {
            if (SUCCEEDED(pMEGAFolder->RegisterTaskDefinition(taskName, pTask,
                    TASK_CREATE_OR_UPDATE, _variant_t(), _variant_t(),
                    TASK_LOGON_INTERACTIVE_TOKEN, _variant_t(L""),
                    &pRegisteredTask)))
            {
                success = true;
                MegaApi::log(MegaApi::LOG_LEVEL_ERROR, "Update task registered OK");
            }
            else
            {
                MegaApi::log(MegaApi::LOG_LEVEL_ERROR, "Error registering update task");
            }
        }
        else
        {
            MegaApi::log(MegaApi::LOG_LEVEL_ERROR, "Error creating update task");
        }
    }
    else
    {
        MegaApi::log(MegaApi::LOG_LEVEL_ERROR, "Error getting root task folder");
    }

    if (pRegisteredTask)
    {
        pRegisteredTask->Release();
    }
    if (pTrigger)
    {
        pTrigger->Release();
    }
    if (pTriggerCollection)
    {
        pTriggerCollection->Release();
    }
    if (pIdleSettings)
    {
        pIdleSettings->Release();
    }
    if (pSettings)
    {
        pSettings->Release();
    }
    if (pPrincipal)
    {
        pPrincipal->Release();
    }
    if (pRegInfo)
    {
        pRegInfo->Release();
    }
    if (pCalendarTrigger)
    {
        pCalendarTrigger->Release();
    }
    if (pAction)
    {
        pAction->Release();
    }
    if (pActionCollection)
    {
        pActionCollection->Release();
    }
    if (pRepetitionPattern)
    {
        pRepetitionPattern->Release();
    }
    if (pExecAction)
    {
        pExecAction->Release();
    }
    if (pTask)
    {
        pTask->Release();
    }
    if (pMEGAFolder)
    {
        pMEGAFolder->Release();
    }
    if (pRootFolder)
    {
        pRootFolder->Release();
    }
    if (pService)
    {
        pService->Release();
    }

    return success;
}

void PlatformImplementation::uninstall()
{
    removeAllSyncsFromLeftPane();

    ITaskService *pService = NULL;
    ITaskFolder *pRootFolder = NULL;
    ITaskFolder *pMEGAFolder = NULL;
    _bstr_t taskBaseName = L"MEGAsync Update Task ";
    LPTSTR stringSID = NULL;

    stringSID = getCurrentSid();
    if (!stringSID)
    {
        return;
    }
    _bstr_t taskName = taskBaseName + stringSID;


    HRESULT initializeSecurityResult = CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, 0, NULL);

    if (initializeSecurityResult == CO_E_NOTINITIALIZED)
    {
        if (SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)))
        {
            initializeSecurityResult = CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, 0, NULL);
        }
    }
    if ( (SUCCEEDED(initializeSecurityResult) || initializeSecurityResult == RPC_E_TOO_LATE /* already called */)
            && SUCCEEDED(CoCreateInstance(CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, IID_ITaskService, (void**)&pService))
            && SUCCEEDED(pService->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t()))
            && SUCCEEDED(pService->GetFolder(_bstr_t( L"\\"), &pRootFolder)))
    {
        if (pRootFolder->CreateFolder(_bstr_t(L"MEGA"), _variant_t(L""), &pMEGAFolder) ==
            kTaskFolderAlreadyExists)
        {
            pRootFolder->GetFolder(_bstr_t(L"MEGA"), &pMEGAFolder);
        }

        if (pMEGAFolder)
        {
            pMEGAFolder->DeleteTask(taskName, 0);
            pMEGAFolder->Release();
        }
        pRootFolder->Release();
    }

    if (pService)
    {
        pService->Release();
    }
}

bool PlatformImplementation::isUserActive()
{
    LASTINPUTINFO lii{};
    lii.cbSize = sizeof(LASTINPUTINFO);
    bool userIsActive = true; // Default to true to avoid blocking
    if (GetLastInputInfo(&lii))
    {
        userIsActive = (GetTickCount() - lii.dwTime) <= Preferences::USER_INACTIVITY_MS;
    }
    return userIsActive;
}

QString PlatformImplementation::getDeviceName()
{
    // First, try to read maker and model
    QSettings settings (QLatin1String("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\BIOS"),
                        QSettings::NativeFormat);
    QString vendor (settings.value(QLatin1String("BaseBoardManufacturer"),
                                   QLatin1String("0")).toString());
    QString model (settings.value(QLatin1String("SystemProductName"),
                                  QLatin1String("0")).toString());

    QString deviceName = vendor + QLatin1String(" ") + model;
    // If failure, empty strings or defaultFactoryBiosName, give hostname.
    if ((vendor.isEmpty() && model.isEmpty()) || deviceName.contains(NotAllowedDefaultFactoryBiosName))
    {
        deviceName = QHostInfo::localHostName();
    }

    return deviceName;
}

void PlatformImplementation::calculateInfoDialogCoordinates(const QRect& rect, int* posx, int* posy)
{
    QPoint position;
    QRect screenGeometry;

    position = QCursor::pos();
    QScreen* currentScreen = QGuiApplication::screenAt(position);
    if (currentScreen)
    {
        screenGeometry = currentScreen->availableGeometry();

        QString otherInfo = QString::fromUtf8("pos = [%1,%2], name = %3").arg(position.x()).arg(position.y()).arg(currentScreen->name());
        logInfoDialogCoordinates("availableGeometry", screenGeometry, otherInfo);

        if (!screenGeometry.isValid())
        {
            screenGeometry = currentScreen->geometry();
            otherInfo = QString::fromUtf8("dialog rect = %1").arg(rectToString(rect));
            logInfoDialogCoordinates("screenGeometry", screenGeometry, otherInfo);

            if (screenGeometry.isValid())
            {
                screenGeometry.setTop(28);
            }
            else
            {
                screenGeometry = rect;
                screenGeometry.setBottom(screenGeometry.bottom() + 4);
                screenGeometry.setRight(screenGeometry.right() + 4);
            }

            logInfoDialogCoordinates("screenGeometry 2", screenGeometry, otherInfo);
        }

        QRect totalGeometry = QGuiApplication::primaryScreen()->geometry();
        APPBARDATA pabd;
        pabd.cbSize = sizeof(APPBARDATA);
        pabd.hWnd = FindWindow(L"Shell_TrayWnd", NULL);
        //TODO: the following only takes into account the position of the tray for the main screen.
        //Alternatively we might want to do that according to where the taskbar is for the targetted screen.
        if (pabd.hWnd && SHAppBarMessage(ABM_GETTASKBARPOS, &pabd)
                && pabd.rc.right != pabd.rc.left && pabd.rc.bottom != pabd.rc.top)
        {
            int size;
            switch (pabd.uEdge)
            {
            case ABE_LEFT:
                position = screenGeometry.bottomLeft();
                if (totalGeometry == screenGeometry)
                {
                    size = pabd.rc.right - pabd.rc.left;
                    size = size * screenGeometry.height() / (pabd.rc.bottom - pabd.rc.top);
                    screenGeometry.setLeft(screenGeometry.left() + size);
                }
                break;
            case ABE_RIGHT:
                position = screenGeometry.bottomRight();
                if (totalGeometry == screenGeometry)
                {
                    size = pabd.rc.right - pabd.rc.left;
                    size = size * screenGeometry.height() / (pabd.rc.bottom - pabd.rc.top);
                    screenGeometry.setRight(screenGeometry.right() - size);
                }
                break;
            case ABE_TOP:
                position = screenGeometry.topRight();
                if (totalGeometry == screenGeometry)
                {
                    size = pabd.rc.bottom - pabd.rc.top;
                    size = size * screenGeometry.width() / (pabd.rc.right - pabd.rc.left);
                    screenGeometry.setTop(screenGeometry.top() + size);
                }
                break;
            case ABE_BOTTOM:
                position = screenGeometry.bottomRight();
                if (totalGeometry == screenGeometry)
                {
                    size = pabd.rc.bottom - pabd.rc.top;
                    size = size * screenGeometry.width() / (pabd.rc.right - pabd.rc.left);
                    screenGeometry.setBottom(screenGeometry.bottom() - size);
                }
                break;
            }

            MegaApi::log(MegaApi::LOG_LEVEL_DEBUG, QString::fromUtf8("Calculating Info Dialog coordinates. pabd.uEdge = %1, pabd.rc = %2")
                         .arg(pabd.uEdge)
                         .arg(QString::fromUtf8("[%1,%2,%3,%4]").arg(pabd.rc.left).arg(pabd.rc.top).arg(pabd.rc.right).arg(pabd.rc.bottom))
                         .toUtf8().constData());

        }

        if (position.x() > screenGeometry.center().x())
        {
            *posx = screenGeometry.right() - rect.width() - 2;
        }
        else
        {
            *posx = screenGeometry.left() + 2;
        }

        if (position.y() > screenGeometry.center().y())
        {
            *posy = screenGeometry.bottom() - rect.height() - 2;
        }
        else
        {
            *posy = screenGeometry.top() + 2;
        }
    }

    QString otherInfo = QString::fromUtf8("dialog rect = %1, posx = %2, posy = %3").arg(rectToString(rect)).arg(*posx).arg(*posy);
    logInfoDialogCoordinates("Final", screenGeometry, otherInfo);
}

QString PlatformImplementation::findMimeType(const QString &extensionWithDot)
{
    return findAssociatedData(ASSOCSTR_CONTENTTYPE, extensionWithDot);
}

QString PlatformImplementation::findAssociatedExecutable(const QString &extensionWithDot)
{
    return findAssociatedData(ASSOCSTR_EXECUTABLE, extensionWithDot);
}

QString PlatformImplementation::findAssociatedModernApp(const QString &extensionWithDot)
{
    const QString associatedAppRegKey = buildAssociatedRegKey(extensionWithDot);
    const QString appFileClass = readAppIdFromRegistry(associatedAppRegKey);
    if (!appFileClass.isEmpty())
    {
        const QString editCommandRegKey = buildEditCommandRegKey(appFileClass);
        return readEditCommand(editCommandRegKey);
    }
    return QString();
}

QString PlatformImplementation::getDefaultVideoPlayer()
{
    WCHAR buff[MAX_PATH];
    if (SHGetFolderPath(0, CSIDL_PROGRAM_FILESX86, NULL, SHGFP_TYPE_CURRENT, buff) == S_OK)
    {
        QString path = QString::fromUtf16((char16_t*)buff);
        path.append(QString::fromUtf8("\\Windows Media Player\\wmplayer.exe"));
        if (QFile(path).exists())
        {
            return path;
        }
    }
    return QString();
}

bool PlatformImplementation::isTraditionalApp(const QString &app)
{
    return app.endsWith(QString::fromLatin1(".exe"));
}

QString PlatformImplementation::buildWindowsModernAppCommand(const QString &app)
{
    const QStringList appParts = app.split(QString::fromLatin1("_"));
    const QString appName = appParts.first();
    const QString appFamilyName = appName + QString::fromLatin1("_") + appParts.last();
    return QString::fromUtf8("shell:appsFolder\\%1!%2").arg(appFamilyName, appName);
}

QString PlatformImplementation::findAssociatedData(const ASSOCSTR type, const QString &extensionWithDot)
{
    QString data;

    DWORD length = 0;
    HRESULT ret = AssocQueryString(0, type, (LPCWSTR)extensionWithDot.utf16(),
                                   NULL, NULL, &length);
    if (ret == S_FALSE)
    {
        WCHAR *buffer = new WCHAR[length];
        ret = AssocQueryString(0, type, (LPCWSTR)extensionWithDot.utf16(),
                               NULL, buffer, &length);
        if (ret == S_OK)
        {
            data = QString::fromUtf16((char16_t*)buffer);
        }
        delete [] buffer;
    }
    return data;
}

QString PlatformImplementation::buildAssociatedRegKey(const QString &extensionWithDot)
{
    const QString baseKey = QString::fromLatin1("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\%1\\UserChoice");
    return baseKey.arg(extensionWithDot);
}

QString PlatformImplementation::buildEditCommandRegKey(const QString &appId)
{
    const QString baseKey = QString::fromLatin1("SOFTWARE\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\PackageRepository\\Extensions\\ProgIDs\\%1");
    return baseKey.arg(appId);
}

QString PlatformImplementation::readEditCommand(const QString &regKey)
{
    HKEY hSubKey;
    const bool ok = openRegistry(HKEY_LOCAL_MACHINE, regKey, hSubKey);
    if (!ok)
    {
        return QString();
    }

    const int valuesCount = getRegKeyValuesCount(hSubKey);
    if (valuesCount < 1)
    {
        return QString();
    }

    for (int i=0; i<valuesCount; ++i)
    {
        const QString keyValue = getRegKeyValue(hSubKey, i);
        if (!keyValue.isEmpty())
        {
            return keyValue;
        }
    }

    return QString();
}

QString PlatformImplementation::readAppIdFromRegistry(const QString &regKey)
{
    HKEY hSubKey;
    const bool ok = openRegistry(HKEY_CURRENT_USER, regKey, hSubKey);
    if (!ok)
    {
        return QString();
    }

    DWORD type;
    TCHAR value[MAX_PATH];
    DWORD valuelen = sizeof(value);
    LONG result = RegQueryValueEx(hSubKey, L"ProgId", NULL, &type, (LPBYTE)value, &valuelen);
    RegCloseKey(hSubKey);

    if (result != ERROR_SUCCESS || type != REG_SZ)
    {
        return QString();
    }

    return QString::fromWCharArray(value);
}

int PlatformImplementation::getRegKeyValuesCount(HKEY regKey)
{
    DWORD valuesCount = 0;
    LONG result = RegQueryInfoKey(regKey, NULL, NULL, NULL, NULL, NULL, NULL,
                             &valuesCount, NULL, NULL, NULL, NULL);
    if (result != ERROR_SUCCESS)
    {
        return -1;
    }
    return static_cast<int>(valuesCount);
}

QString PlatformImplementation::getRegKeyValue(HKEY regKey, const int valueIndex)
{
    const int bufferSize = 16383;
    TCHAR  valueBuffer[bufferSize];
    DWORD outBufferSize = bufferSize;
    valueBuffer[0] = '\0';
    LONG result = RegEnumValue(regKey, valueIndex, valueBuffer, &outBufferSize,
                               NULL, NULL, NULL, NULL);
    return (result == ERROR_SUCCESS ) ? QString::fromWCharArray(valueBuffer) : QString();
}

bool PlatformImplementation::openRegistry(HKEY baseKey, const QString &regKeyPath, HKEY &openedKey)
{
    const std::wstring wideRegKey = regKeyPath.toStdWString();
    LONG result = RegOpenKeyEx(baseKey, wideRegKey.c_str(), 0, KEY_READ, &openedKey);
    return (result == ERROR_SUCCESS);
}

DriveSpaceData PlatformImplementation::getDriveData(const QString &path)
{
    DriveSpaceData data;
    // Network paths in Windows such as \\<ip>\<dir> are not handled by QStorageInfo,
    // so we can't get available space this way.
    const QByteArray pathArray = path.toUtf8();

    ULARGE_INTEGER freeBytesAvailableToUser;
    ULARGE_INTEGER totalBytes;
    ULARGE_INTEGER totalFreeBytes;
    BOOL ok = GetDiskFreeSpaceExA(pathArray.constData(),
                                &freeBytesAvailableToUser,
                                &totalBytes,
                                &totalFreeBytes);
    data.mIsReady = (ok == TRUE);
    data.mAvailableSpace = totalFreeBytes.QuadPart;
    data.mTotalSpace = totalBytes.QuadPart;
    return data;
}

void PlatformImplementation::runPostAutoUpdateStep()
{
    const QLatin1String SHELL_EXT_64("ShellExtX64.dll");
    const QLatin1String SHELL_EXT_32("ShellExtX32.dll");

    QSettings clsidKey(QLatin1String("HKEY_CLASSES_ROOT\\CLSID"), QSettings::NativeFormat);

    foreach(const QString& subKey, clsidKey.childGroups())
    {
        QString inprocPath = QLatin1String("HKEY_CLASSES_ROOT\\CLSID\\") + subKey +
                             QLatin1String("\\InProcServer32");
        QSettings inprocKey(inprocPath, QSettings::NativeFormat);
        QString dllPath = inprocKey.value(QLatin1String(".")).toString();

        if (!dllPath.isEmpty())
        {
            QString baseName = QFileInfo(dllPath).fileName();
            if (baseName == SHELL_EXT_64 || baseName == SHELL_EXT_32)
            {
                LPCWSTR lpcwstr = reinterpret_cast<LPCWSTR>(dllPath.utf16());

                typedef HRESULT(STDAPICALLTYPE * ShellExtRegisterFunc)();
                HMODULE hModule = LoadLibrary(lpcwstr);
                if (hModule)
                {
                    FARPROC proc = GetProcAddress(hModule, "installPostUpdateContextMenus");
                    if (!proc)
                    {
                        proc = GetProcAddress(hModule, "installSparsePackage");
                    }

                    if (proc)
                    {
                        ShellExtRegisterFunc registerFunc =
                            reinterpret_cast<ShellExtRegisterFunc>(reinterpret_cast<void*>(proc));
                        registerFunc();
                    }

                    FreeLibrary(hModule);
                }

                break;
            }
        }
    }
}

#if defined(ENABLE_SDK_ISOLATED_GFX)
QString PlatformImplementation::getGfxProviderPath()
{
    return QCoreApplication::applicationDirPath() +
           QLatin1String("/mega-desktop-app-gfxworker.exe");
}
#endif

Preferences::ThemeAppeareance PlatformImplementation::getPanelTheme() const
{
    return getCurrentThemeAppearance().systemScheme;
}

QStringList PlatformImplementation::getScreenshotsLocation()
{
    QStringList directories;
    mScreenshotsLocationPending = false;

    // Where Win+PrtScn always auto-saves, whatever the Snipping Tool is
    // configured to do.
    const QString defaultScreenshotsPath =
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) +
        QString::fromUtf8("/Screenshots");

    // The Snipping Tool's own auto-save folder, if the user relocated it.
    QString snippingToolPath;

    if (!mSnippingToolSettings)
    {
        // Created on first use, so nothing is held open unless screenshot
        // detection runs.
        mSnippingToolSettings = new SnippingToolSettings(this);
        connect(mSnippingToolSettings,
                &SnippingToolSettings::autoSaveFolderTokenChanged,
                this,
                &PlatformImplementation::screenshotsLocationChanged);

        // Single shot, re-armed below by each call that still needs it: once
        // nobody asks any more (detection turned off), it stops by itself.
        mScreenshotsLocationRetryTimer = new QTimer(this);
        mScreenshotsLocationRetryTimer->setSingleShot(true);
        connect(mScreenshotsLocationRetryTimer,
                &QTimer::timeout,
                this,
                &PlatformImplementation::screenshotsLocationChanged);

        connect(mSnippingToolSettings,
                &SnippingToolSettings::toolExited,
                this,
                [this]()
                {
                    mScreenshotsLocationFastRetries = SCREENSHOTS_LOCATION_FAST_RETRIES;
                    mScreenshotsLocationRetryTimer->start(SCREENSHOTS_LOCATION_FAST_RETRY_MS);
                });
    }

    const QString screenshotsToken = mSnippingToolSettings->autoSaveFolderToken();
    if (!screenshotsToken.isEmpty())
    {
        // The token names an entry of the Snipping Tool's FutureAccessList,
        // kept in its private hive.
        const std::wstring userClassesDat =
            SnippingToolSettings::packageRoot() + L"\\SystemAppData\\Helium\\UserClasses.dat";

        const QString previousFolder = mSnippingToolFolder;
        const QString snippingToolConfiguredPath =
            resolveSnippingToolFolder(userClassesDat, screenshotsToken);
        if (!snippingToolConfiguredPath.isEmpty())
        {
            // Normalize to Qt separators: ScreenCaptureDetector compares
            // against QStandardPaths forward-slash values.
            const QString resolved =
                QDir::cleanPath(QDir::fromNativeSeparators(snippingToolConfiguredPath));
            if (!resolved.isEmpty())
            {
                // Logged once per folder: this runs again on every change.
                if (!QDir(resolved).exists() && snippingToolConfiguredPath != previousFolder)
                {
                    // Kept anyway: the detector watches the parent and
                    // attaches the folder when it appears.
                    MegaApi::log(MegaApi::LOG_LEVEL_WARNING,
                                 QString::fromUtf8(
                                     "Configured Snipping Tool screenshots folder not found: %1")
                                     .arg(resolved)
                                     .toUtf8()
                                     .constData());
                }

                snippingToolPath = resolved;
            }
        }
    }

    // A relocation is announced by the settings themselves, except in two
    // cases that need asking again: the token is new but the hive naming its
    // folder is locked (it can be for as long as the tool runs, which it does
    // right after a relocation), or the settings could not be watched (the
    // tool has not been installed or run yet). The tool's exit is what
    // releases the hive, so it triggers a quick burst of retries; the slow
    // one covers the rest. Each retry is announced as a possible change.
    if (mScreenshotsLocationPending)
    {
        mSnippingToolSettings->watchToolExit();
    }

    if (mScreenshotsLocationPending || !mSnippingToolSettings->isWatching())
    {
        if (mScreenshotsLocationFastRetries > 0)
        {
            --mScreenshotsLocationFastRetries;
            mScreenshotsLocationRetryTimer->start(SCREENSHOTS_LOCATION_FAST_RETRY_MS);
        }
        else
        {
            mScreenshotsLocationRetryTimer->start(SCREENSHOTS_LOCATION_RETRY_MS);
        }
    }
    else
    {
        mScreenshotsLocationFastRetries = 0;
        mScreenshotsLocationRetryTimer->stop();
    }

    // Both, not one or the other: relocating the Snipping Tool's auto-save
    // folder does not move Win+PrtScn, which keeps writing to
    // Pictures\Screenshots. Replacing the default here meant a user who had
    // relocated it lost detection of every Win+PrtScn capture.
    // ScreenCaptureDetector normalizes and de-duplicates the list, and watches
    // the parent of a folder that does not exist yet, so listing both is free.
    directories << defaultScreenshotsPath;
    if (!snippingToolPath.isEmpty())
    {
        directories << snippingToolPath;
    }

    return directories;
}

bool PlatformImplementation::isScreenshotsLocationPending() const
{
    return mScreenshotsLocationPending;
}

// Read raw bytes from a file that may be shared-locked by the OS. inUse tells
// a file another process holds exclusively apart from a missing one.
std::vector<BYTE> PlatformImplementation::readFileLocked(const std::wstring& path, bool& inUse)
{
    inUse = false;
    HANDLE h = CreateFileW(path.c_str(),
                           GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr,
                           OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL,
                           nullptr);

    if (h == INVALID_HANDLE_VALUE)
    {
        inUse = GetLastError() == ERROR_SHARING_VIOLATION;
        return {};
    }

    // Closes on every exit, including the exception a failed allocation below
    // would throw past the old CloseHandle() call.
    const std::unique_ptr<void, decltype(&::CloseHandle)> handleGuard(h, &::CloseHandle);

    // GetFileSizeEx, not GetFileSize: the latter reports failure by returning
    // INVALID_FILE_SIZE (0xFFFFFFFF), which used to go straight into the
    // vector's size and request a 4GiB allocation, throwing std::bad_alloc out
    // of a call path with no handler. It also truncates sizes above 4GiB.
    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(h, &fileSize))
    {
        return {};
    }

    // The only caller reads UserClasses.dat, a registry hive of at most a few
    // MB. Anything larger is not the file we expect, so refuse it rather than
    // pulling it into memory. An empty result is the failure signal the caller
    // already handles.
    constexpr LONGLONG MAX_READ_BYTES = 64LL * 1024 * 1024;
    if (fileSize.QuadPart <= 0 || fileSize.QuadPart > MAX_READ_BYTES)
    {
        return {};
    }

    std::vector<BYTE> buf(static_cast<size_t>(fileSize.QuadPart));
    DWORD read = 0;
    if (!ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &read, nullptr))
    {
        return {};
    }

    // A short read leaves the tail zero-filled, and the scanners downstream
    // cannot distinguish that from real hive content. Keep only what arrived.
    buf.resize(read);

    return buf;
}

// Resolve a Snipping Tool FutureAccessList token to the folder it names.
//
// The entry lives in the tool's private registry hive. That file cannot be
// opened through the registry API from here (RegLoadAppKey rejects it,
// RegLoadKey needs a privilege), so it is read as bytes and walked with
// RegistryHiveReader. It cannot be read at all while the Snipping Tool runs:
// the system holds it exclusively until the tool's process exits, which need
// not be when its window closes. The folder last resolved for the same token
// answers meanwhile; a token not seen before is reported through
// isScreenshotsLocationPending() so the detector keeps what it watches and
// asks again later.
//
// A byte scan for the first drive-letter string after the token used to stand
// in for the hive walk. The entry carries a serialized shell link whose
// localized folder names ("...\windows.storage.dll,-NNNNN") and MUI cache
// strings sit in the same region, so the scan returned those on some machines
// and the folder was never watched.
QString PlatformImplementation::resolveSnippingToolFolder(const std::wstring& userClassesDat,
                                                          const QString& token)
{
    bool inUse = false;
    const std::vector<BYTE> hive = readFileLocked(userClassesDat, inUse);
    if (hive.empty())
    {
        if (inUse)
        {
            if (token == mSnippingToolToken)
            {
                return mSnippingToolFolder;
            }

            mScreenshotsLocationPending = true;
            if (token != mSnippingToolLoggedToken)
            {
                mSnippingToolLoggedToken = token;
                MegaApi::log(MegaApi::LOG_LEVEL_INFO,
                             "Snipping Tool settings are in use by another process; its "
                             "screenshots folder will be resolved when they are released");
            }
        }
        return QString();
    }

    const RegistryHiveReader reader(
        QByteArray::fromRawData(reinterpret_cast<const char*>(hive.data()),
                                static_cast<int>(hive.size())));
    const QStringList entry{QString::fromUtf8("Local Settings"),
                            QString::fromUtf8("Software"),
                            QString::fromUtf8("Microsoft"),
                            QString::fromUtf8("Windows"),
                            QString::fromUtf8("CurrentVersion"),
                            QString::fromUtf8("AppModel"),
                            QString::fromUtf8("SystemAppData"),
                            QString::fromUtf8("Microsoft.ScreenSketch_8wekyb3d8bbwe"),
                            QString::fromUtf8("PersistedStorageItemTable"),
                            QString::fromUtf8("ManagedByApp"),
                            token};

    // "Metadata" holds the plain path; "FilePath" the same under its volume
    // GUID, kept as a fallback should a Windows release drop the former.
    QString folder = reader.readString(entry, QString::fromUtf8("Metadata"));
    if (folder.isEmpty())
    {
        folder = resolveVolumeGuidPath(reader.readString(entry, QString::fromUtf8("FilePath")));
    }

    if (!folder.isEmpty())
    {
        mSnippingToolToken = token;
        mSnippingToolFolder = folder;
    }
    else if (token != mSnippingToolLoggedToken)
    {
        mSnippingToolLoggedToken = token;
        MegaApi::log(MegaApi::LOG_LEVEL_WARNING,
                     QString::fromUtf8("Snipping Tool screenshots folder entry not found for "
                                       "token %1 (hive %2)")
                         .arg(token,
                              reader.isValid() ? QString::fromUtf8("valid") :
                                                 QString::fromUtf8("unreadable"))
                         .toUtf8()
                         .constData());
    }

    return folder;
}

// "\\?\Volume{GUID}\rest" -> "C:\rest". Anything else is returned as is; a
// volume without a drive letter yields empty.
QString PlatformImplementation::resolveVolumeGuidPath(const QString& path)
{
    static const QString VOLUME_PREFIX = QString::fromUtf8("\\\\?\\Volume{");
    if (!path.startsWith(VOLUME_PREFIX, Qt::CaseInsensitive))
    {
        return path;
    }

    const int volumeEnd = path.indexOf(QLatin1Char('\\'), VOLUME_PREFIX.size());
    if (volumeEnd < 0)
    {
        return QString();
    }

    const std::wstring volume = path.left(volumeEnd + 1).toStdWString();
    std::vector<wchar_t> mountPoints(MAX_PATH * 4);
    DWORD length = 0;
    if (!GetVolumePathNamesForVolumeNameW(volume.c_str(),
                                          mountPoints.data(),
                                          static_cast<DWORD>(mountPoints.size()),
                                          &length) ||
        length == 0 || mountPoints[0] == L'\0')
    {
        return QString();
    }

    // The first entry of the multi-string is the drive letter when there is one.
    return QString::fromWCharArray(mountPoints.data()) + path.mid(volumeEnd + 1);
}
