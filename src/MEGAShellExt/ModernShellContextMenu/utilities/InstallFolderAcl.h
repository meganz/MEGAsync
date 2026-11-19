#ifndef INSTALL_FOLDER_ACL_H
#define INSTALL_FOLDER_ACL_H

#include <filesystem>

// Permissions of the MEGAsync installation folder, where the Windows 11 context menu package is
// registered (its external location). Win32 and the standard library only: also compiled into the
// unit tests.
namespace InstallFolderAcl
{
// Whether `folder` is the root of a volume, however it is named (a drive, a folder a volume is
// mounted in, a volume GUID path), or a known system or shared folder (ProgramData, the user's
// AppData, the users' profiles, Program Files, Windows...), which must never get its permissions
// reset. A comparison that fails counts as a match. `folder` may be a final path (\\?\C:\...).
bool isSystemFolder(const std::filesystem::path& folder);

// Whether the existing `folder` is ProgramData or inside it, where all-users installations live,
// links resolved. A folder that cannot be opened counts as inside.
bool isInProgramData(const std::filesystem::path& folder);

// Whether reset() may change `folder`: a MEGAsync installation (it holds MEGAsync.exe) that is not
// a link, the root of a volume or a system folder, whose DACL a reset can only narrow: not
// protected, and its own entries are allow entries (plain or conditional), none for OWNER RIGHTS.
// Removing them then only removes access. The root of a volume is told from the open folder
// itself, whatever path leads to it. Never an all-users installation (inside ProgramData): the
// installer may give its folder entries of its own that unelevated updates rely on, and the
// updaters repair its files. Also false when this user may not change the folder's permissions.
bool canReset(const std::filesystem::path& folder);

// When canReset() allows it, gives `folder` an empty, unprotected DACL: the folder loses its own
// entries and keeps what it inherits from its parent, and the items in it compute their inherited
// entries from it again (their own entries stay; links inside are not followed). The folder is
// opened once, without following a link at its path, and both the checks and the change act on
// that one object. Returns false when refused or when the change fails.
bool reset(const std::filesystem::path& folder);
}

#endif // INSTALL_FOLDER_ACL_H
