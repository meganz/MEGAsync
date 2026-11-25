#ifndef WINDOWS_ACL_TEST_UTILS_H
#define WINDOWS_ACL_TEST_UTILS_H

#include <QtGlobal>

#ifdef Q_OS_WINDOWS
#include <AccCtrl.h>
#include <Aclapi.h>
#include <Windows.h>

#include <QDir>
#include <QList>
#include <QString>

#include <algorithm>
#include <string>

// Access entry helpers for the installation permission tests
namespace WindowsAclTestUtils
{
// The ACE flags of every entry granting access to `sidType` in the DACL of `itemPath`
inline QList<int> aceFlags(const QString& itemPath, WELL_KNOWN_SID_TYPE sidType)
{
    QList<int> flags;
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD sidSize(sizeof(sid));
    if (!CreateWellKnownSid(sidType, nullptr, sid, &sidSize))
    {
        return flags;
    }

    const std::wstring nativePath(QDir::toNativeSeparators(itemPath).toStdWString());
    PACL dacl(nullptr);
    PSECURITY_DESCRIPTOR securityDescriptor(nullptr);
    if (GetNamedSecurityInfoW(nativePath.c_str(),
                              SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION,
                              nullptr,
                              nullptr,
                              &dacl,
                              nullptr,
                              &securityDescriptor) != ERROR_SUCCESS)
    {
        return flags;
    }

    for (DWORD index = 0; dacl && index < dacl->AceCount; ++index)
    {
        ACCESS_ALLOWED_ACE* ace(nullptr);
        if (GetAce(dacl, index, reinterpret_cast<void**>(&ace)) &&
            ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && EqualSid(&ace->SidStart, sid))
        {
            flags.append(ace->Header.AceFlags);
        }
    }
    LocalFree(securityDescriptor);
    return flags;
}

// Whether the item has an entry for `sidType` that it inherited from its parent
inline bool hasInheritedEntry(const QString& itemPath, WELL_KNOWN_SID_TYPE sidType)
{
    const QList<int> flags(aceFlags(itemPath, sidType));
    return std::any_of(flags.cbegin(),
                       flags.cend(),
                       [](int aceFlags)
                       {
                           return (aceFlags & INHERITED_ACE) != 0;
                       });
}

// Whether the item has an entry for `sidType` of its own, not inherited
inline bool hasExplicitEntry(const QString& itemPath, WELL_KNOWN_SID_TYPE sidType)
{
    const QList<int> flags(aceFlags(itemPath, sidType));
    return std::any_of(flags.cbegin(),
                       flags.cend(),
                       [](int aceFlags)
                       {
                           return (aceFlags & INHERITED_ACE) == 0;
                       });
}

// Whether the folder has an entry for `sidType` of its own that the items created in it inherit
inline bool hasExplicitInheritableEntry(const QString& folderPath, WELL_KNOWN_SID_TYPE sidType)
{
    const QList<int> flags(aceFlags(folderPath, sidType));
    return std::any_of(flags.cbegin(),
                       flags.cend(),
                       [](int aceFlags)
                       {
                           return (aceFlags & INHERITED_ACE) == 0 &&
                                  (aceFlags & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)) != 0;
                       });
}

// Grants `sidType` read access to the item, also inherited by what a folder will contain with
// SUB_CONTAINERS_AND_OBJECTS_INHERIT (as the sparse package registration does)
inline bool grantRead(const QString& itemPath, WELL_KNOWN_SID_TYPE sidType, DWORD inheritance)
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD sidSize(sizeof(sid));
    if (!CreateWellKnownSid(sidType, nullptr, sid, &sidSize))
    {
        return false;
    }

    std::wstring nativePath(QDir::toNativeSeparators(itemPath).toStdWString());
    PACL oldDacl(nullptr);
    PSECURITY_DESCRIPTOR securityDescriptor(nullptr);
    if (GetNamedSecurityInfoW(nativePath.c_str(),
                              SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION,
                              nullptr,
                              nullptr,
                              &oldDacl,
                              nullptr,
                              &securityDescriptor) != ERROR_SUCCESS)
    {
        return false;
    }

    EXPLICIT_ACCESSW access{};
    access.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
    access.grfAccessMode = GRANT_ACCESS;
    access.grfInheritance = inheritance;
    access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    access.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    access.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);

    PACL newDacl(nullptr);
    const bool granted(SetEntriesInAclW(1, &access, oldDacl, &newDacl) == ERROR_SUCCESS &&
                       SetNamedSecurityInfoW(nativePath.data(),
                                             SE_FILE_OBJECT,
                                             DACL_SECURITY_INFORMATION,
                                             nullptr,
                                             nullptr,
                                             newDacl,
                                             nullptr) == ERROR_SUCCESS);
    LocalFree(newDacl);
    LocalFree(securityDescriptor);
    return granted;
}

// Leaves only read access, to the item's owner: an OWNER RIGHTS entry replaces the owner's
// implicit right to change the permissions. Deleting the item still works through its folder.
inline bool restrictOwnerToRead(const QString& itemPath)
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD sidSize(sizeof(sid));
    if (!CreateWellKnownSid(WinCreatorOwnerRightsSid, nullptr, sid, &sidSize))
    {
        return false;
    }

    EXPLICIT_ACCESSW access{};
    access.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
    access.grfAccessMode = SET_ACCESS;
    access.grfInheritance = NO_INHERITANCE;
    access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    access.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    access.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);

    PACL dacl(nullptr);
    if (SetEntriesInAclW(1, &access, nullptr, &dacl) != ERROR_SUCCESS)
    {
        return false;
    }

    std::wstring nativePath(QDir::toNativeSeparators(itemPath).toStdWString());
    const bool restricted(
        SetNamedSecurityInfoW(nativePath.data(),
                              SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                              nullptr,
                              nullptr,
                              dacl,
                              nullptr) == ERROR_SUCCESS);
    LocalFree(dacl);
    return restricted;
}
}
#endif

#endif // WINDOWS_ACL_TEST_UTILS_H
