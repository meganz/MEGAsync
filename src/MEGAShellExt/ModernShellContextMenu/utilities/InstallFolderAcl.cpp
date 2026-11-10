#include "InstallFolderAcl.h"

#include <aclapi.h>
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

// The final path of an existing folder, links resolved and names normalized (\\?\C:\...), or an
// empty string when it cannot be opened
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

    std::wstring path(MAX_PATH, L'\0');
    DWORD length = GetFinalPathNameByHandleW(handle, path.data(), DWORD(path.size()), 0);
    if (length >= path.size())
    {
        // Too small: the length needed, terminator included
        path.resize(length);
        length = GetFinalPathNameByHandleW(handle, path.data(), DWORD(path.size()), 0);
    }
    CloseHandle(handle);
    path.resize(length < path.size() ? length : 0);
    return path;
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
bool canOnlyNarrow(const std::filesystem::path& folder)
{
    BYTE ownerRights[SECURITY_MAX_SID_SIZE];
    DWORD ownerRightsSize(sizeof(ownerRights));
    if (!CreateWellKnownSid(WinCreatorOwnerRightsSid, nullptr, ownerRights, &ownerRightsSize))
    {
        return false;
    }

    PACL dacl(nullptr);
    PSECURITY_DESCRIPTOR securityDescriptor(nullptr);
    if (GetNamedSecurityInfoW(folder.c_str(),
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
}

namespace InstallFolderAcl
{
bool isSystemFolder(const std::filesystem::path& folder)
{
    if (!folder.has_relative_path())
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
    if (folder.empty() || !folder.is_absolute())
    {
        return false;
    }

    const DWORD attributes = GetFileAttributesW(folder.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        return false;
    }

    std::error_code error;
    return std::filesystem::is_regular_file(folder / L"MEGAsync.exe", error) &&
           !isSystemFolder(folder) && !isInProgramData(folder) && canOnlyNarrow(folder);
}

bool reset(const std::filesystem::path& folder)
{
    if (!canReset(folder))
    {
        return false;
    }

    ACL emptyAcl;
    if (!InitializeAcl(&emptyAcl, sizeof(emptyAcl), ACL_REVISION))
    {
        return false;
    }

    std::wstring nativePath(folder.wstring());
    return SetNamedSecurityInfoW(nativePath.data(),
                                 SE_FILE_OBJECT,
                                 DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                                 nullptr,
                                 nullptr,
                                 &emptyAcl,
                                 nullptr) == ERROR_SUCCESS;
}
}
