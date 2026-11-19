#include "InstallFolderAcl.h"

#include <aclapi.h>
#include <algorithm>
#include <shlobj.h>
#include <string>
#include <system_error>
#include <windows.h>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

namespace
{
const KNOWNFOLDERID* const SYSTEM_FOLDERS[] = {
    &FOLDERID_ProgramData,
    &FOLDERID_LocalAppData,
    &FOLDERID_RoamingAppData,
    &FOLDERID_LocalAppDataLow,
    &FOLDERID_Profile,
    &FOLDERID_UserProfiles,
    &FOLDERID_Public,
    &FOLDERID_ProgramFiles,
    &FOLDERID_ProgramFilesX86,
    &FOLDERID_ProgramFilesX64,
    &FOLDERID_ProgramFilesCommon,
    &FOLDERID_ProgramFilesCommonX86,
    &FOLDERID_ProgramFilesCommonX64,
    &FOLDERID_Windows,
    &FOLDERID_System,
    &FOLDERID_SystemX86,
};

// A 32-bit process cannot get the 64-bit Program Files folders as known folders: their paths, in
// both registry views
const wchar_t* const PROGRAM_FILES_KEY = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion";
const wchar_t* const PROGRAM_FILES_64_VALUES[] = {L"ProgramW6432Dir", L"CommonW6432Dir"};

// A comparison that fails against an existing system folder counts as a match
bool isSameFolder(const std::filesystem::path& folder, const std::filesystem::path& systemFolder)
{
    std::error_code error;
    const bool same = std::filesystem::equivalent(folder, systemFolder, error);
    std::error_code existsError;
    return same || (error && std::filesystem::exists(systemFolder, existsError));
}

// `folder` without the \\?\ prefix of a final path (\\?\UNC\server\share becomes
// \\server\share): the standard library would read the prefix as a root name of its own, and
// \\?\C:\ as a path below it rather than a drive root
std::filesystem::path withoutFinalPathPrefix(const std::filesystem::path& folder)
{
    const std::wstring& path(folder.native());
    const std::wstring uncPrefix(L"\\\\?\\UNC\\");
    const std::wstring prefix(L"\\\\?\\");
    if (path.size() >= uncPrefix.size() && CompareStringOrdinal(path.c_str(),
                                                                int(uncPrefix.size()),
                                                                uncPrefix.c_str(),
                                                                int(uncPrefix.size()),
                                                                TRUE) == CSTR_EQUAL)
    {
        return std::filesystem::path(L"\\\\" + path.substr(uncPrefix.size()));
    }
    if (path.compare(0, prefix.size(), prefix) == 0)
    {
        return std::filesystem::path(path.substr(prefix.size()));
    }
    return folder;
}

// The final path of an open folder, names normalized (\\?\C:\...), or an empty string when it
// cannot be read. `flags` chooses how the volume is written: as a drive unless told otherwise.
std::wstring finalPathOf(HANDLE handle, DWORD flags = VOLUME_NAME_DOS)
{
    std::wstring path(MAX_PATH, L'\0');
    DWORD length = GetFinalPathNameByHandleW(handle, path.data(), DWORD(path.size()), flags);
    if (length >= path.size())
    {
        // Too small: the length needed, terminator included
        path.resize(length);
        length = GetFinalPathNameByHandleW(handle, path.data(), DWORD(path.size()), flags);
    }
    path.resize(length < path.size() ? length : 0);
    return path;
}

// The final path of an existing folder, links resolved, or an empty string when it cannot be
// opened
std::wstring finalPath(const std::filesystem::path& folder)
{
    const HANDLE handle = CreateFileW(folder.c_str(),
                                      FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr,
                                      OPEN_EXISTING,
                                      FILE_FLAG_BACKUP_SEMANTICS,
                                      nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return std::wstring();
    }

    const std::wstring path(finalPathOf(handle));
    CloseHandle(handle);
    return path;
}

// Opens `folder` to read and change its permissions, and gives its final path in `resolved`.
// A link at `folder` is refused, not followed, and so is anything but a folder. The checks and
// the reset then act on this one object, whatever replaces the path afterwards.
// INVALID_HANDLE_VALUE when refused or when it cannot be opened for that.
HANDLE openFolder(const std::filesystem::path& folder, std::wstring& resolved)
{
    if (folder.empty() || !folder.is_absolute())
    {
        return INVALID_HANDLE_VALUE;
    }

    const HANDLE handle = CreateFileW(folder.c_str(),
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
        !(tagInfo.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (tagInfo.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        CloseHandle(handle);
        return INVALID_HANDLE_VALUE;
    }

    resolved = finalPathOf(handle);
    if (resolved.empty())
    {
        CloseHandle(handle);
        return INVALID_HANDLE_VALUE;
    }
    return handle;
}

// Whether removing the entry, as a reset does, can only remove access. Inherited entries stay. An
// explicit entry must be an allow entry, plain or conditional (the package registration adds one
// that lets only the package's processes read), and not for OWNER RIGHTS: that one limits what the
// owner may do, so removing it would give the owner back the right to change the permissions.
bool canRemoveOnlyAccess(const ACE_HEADER* ace, PSID ownerRights)
{
    if (ace->AceFlags & INHERITED_ACE)
    {
        return true;
    }

    // Both start with the mask and the SID; the condition follows the SID
    if (ace->AceType != ACCESS_ALLOWED_ACE_TYPE && ace->AceType != ACCESS_ALLOWED_CALLBACK_ACE_TYPE)
    {
        return false;
    }

    const auto* allowed = reinterpret_cast<const ACCESS_ALLOWED_ACE*>(ace);
    return !EqualSid(const_cast<DWORD*>(&allowed->SidStart), ownerRights);
}

// Not protected, and only entries whose removal can only remove access
bool canOnlyNarrow(HANDLE folder)
{
    BYTE ownerRights[SECURITY_MAX_SID_SIZE];
    DWORD ownerRightsSize(sizeof(ownerRights));
    if (!CreateWellKnownSid(WinCreatorOwnerRightsSid, nullptr, ownerRights, &ownerRightsSize))
    {
        return false;
    }

    PACL dacl(nullptr);
    PSECURITY_DESCRIPTOR securityDescriptor(nullptr);
    if (GetSecurityInfo(folder,
                        SE_FILE_OBJECT,
                        DACL_SECURITY_INFORMATION,
                        nullptr,
                        nullptr,
                        &dacl,
                        nullptr,
                        &securityDescriptor) != ERROR_SUCCESS)
    {
        return false;
    }

    SECURITY_DESCRIPTOR_CONTROL control(0);
    DWORD revision(0);
    bool narrowsOnly = dacl &&
                       GetSecurityDescriptorControl(securityDescriptor, &control, &revision) &&
                       !(control & SE_DACL_PROTECTED);
    for (DWORD index = 0; narrowsOnly && index < dacl->AceCount; ++index)
    {
        ACE_HEADER* ace(nullptr);
        narrowsOnly = GetAce(dacl, index, reinterpret_cast<void**>(&ace)) &&
                      canRemoveOnlyAccess(ace, ownerRights);
    }

    LocalFree(securityDescriptor);
    return narrowsOnly;
}

// Whether the open folder is the root of its volume: its path without the volume is a lone
// backslash, whatever names the volume and wherever it is mounted. A path that cannot be read
// counts as a root.
bool isVolumeRoot(HANDLE handle)
{
    const std::wstring path(finalPathOf(handle, VOLUME_NAME_NONE));
    return path.empty() || path == L"\\";
}

// Whether the open folder, named by its final path, is a MEGAsync installation that may be reset
bool mayReset(HANDLE handle, const std::filesystem::path& resolved)
{
    std::error_code error;
    return std::filesystem::is_regular_file(resolved / L"MEGAsync.exe", error) &&
           !isVolumeRoot(handle) && !InstallFolderAcl::isSystemFolder(resolved) &&
           !InstallFolderAcl::isInProgramData(resolved) && canOnlyNarrow(handle);
}
}

namespace InstallFolderAcl
{
bool isSystemFolder(const std::filesystem::path& folder)
{
    // A drive root, also as reset() sees it: the final path of the open folder
    if (!withoutFinalPathPrefix(folder).has_relative_path())
    {
        return true;
    }

    // The root of a volume named another way: a folder a volume is mounted in, a volume GUID path.
    // The volume path of a root is the root itself. It is never longer than `folder` with a
    // backslash added, unless `folder` is relative.
    std::wstring path(folder.native());
    if (path.back() != L'\\')
    {
        path += L'\\';
    }
    std::wstring volumePath(std::max<size_t>(MAX_PATH, path.size() + 1), L'\0');
    if (!GetVolumePathNameW(folder.c_str(), volumePath.data(), DWORD(volumePath.size())))
    {
        return true;
    }
    volumePath.resize(wcslen(volumePath.c_str()));
    if (volumePath.empty() || volumePath.back() != L'\\')
    {
        volumePath += L'\\';
    }
    if (CompareStringOrdinal(path.c_str(),
                             int(path.size()),
                             volumePath.c_str(),
                             int(volumePath.size()),
                             TRUE) == CSTR_EQUAL)
    {
        return true;
    }

    for (const KNOWNFOLDERID* id: SYSTEM_FOLDERS)
    {
        PWSTR knownPath(nullptr);
        const bool same =
            SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DEFAULT, nullptr, &knownPath)) &&
            isSameFolder(folder, knownPath);
        // Freed even on failure, as SHGetKnownFolderPath requires
        CoTaskMemFree(knownPath);
        if (same)
        {
            return true;
        }
    }

    for (const wchar_t* value: PROGRAM_FILES_64_VALUES)
    {
        wchar_t path[MAX_PATH] = {0};
        DWORD size(sizeof(path));
        if (RegGetValueW(HKEY_LOCAL_MACHINE,
                         PROGRAM_FILES_KEY,
                         value,
                         RRF_RT_REG_SZ,
                         nullptr,
                         path,
                         &size) == ERROR_SUCCESS &&
            isSameFolder(folder, path))
        {
            return true;
        }
    }
    return false;
}

bool isInProgramData(const std::filesystem::path& folder)
{
    PWSTR knownPath(nullptr);
    const std::wstring programData(
        SUCCEEDED(
            SHGetKnownFolderPath(FOLDERID_ProgramData, KF_FLAG_DEFAULT, nullptr, &knownPath)) ?
            finalPath(knownPath) :
            std::wstring());
    // Freed even on failure, as SHGetKnownFolderPath requires
    CoTaskMemFree(knownPath);
    const std::wstring path(finalPath(folder));
    if (programData.empty() || path.empty())
    {
        return true;
    }

    // ProgramData itself or a path below it, compared case-insensitively as the file system does
    return path.size() >= programData.size() &&
           (path.size() == programData.size() || path[programData.size()] == L'\\') &&
           CompareStringOrdinal(path.c_str(),
                                int(programData.size()),
                                programData.c_str(),
                                int(programData.size()),
                                TRUE) == CSTR_EQUAL;
}

bool canReset(const std::filesystem::path& folder)
{
    std::wstring resolved;
    const HANDLE handle = openFolder(folder, resolved);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    const bool allowed = mayReset(handle, resolved);
    CloseHandle(handle);
    return allowed;
}

bool reset(const std::filesystem::path& folder)
{
    std::wstring resolved;
    const HANDLE handle = openFolder(folder, resolved);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    ACL emptyAcl;
    const bool done =
        mayReset(handle, resolved) && InitializeAcl(&emptyAcl, sizeof(emptyAcl), ACL_REVISION) &&
        SetSecurityInfo(handle,
                        SE_FILE_OBJECT,
                        DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                        nullptr,
                        nullptr,
                        &emptyAcl,
                        nullptr) == ERROR_SUCCESS;
    CloseHandle(handle);
    return done;
}
}
