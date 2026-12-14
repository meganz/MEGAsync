#ifndef MEGA_EXT_CLIENT_H
#define MEGA_EXT_CLIENT_H

#include "MEGAShellExt.h"

gchar *mega_ext_client_get_string(MEGAExt *mega_ext, int stringID, int numFiles, int numFolders);
FileState mega_ext_client_get_path_state(MEGAExt *mega_ext, const gchar *path, int forceGetState);
gboolean mega_ext_client_paste_link(MEGAExt *mega_ext, const gchar *path);
gboolean mega_ext_client_upload(MEGAExt *mega_ext, const gchar *path);
gboolean mega_ext_client_end_request(MEGAExt *mega_ext);
gboolean mega_ext_client_open_link(MEGAExt *mega_ext, const gchar *path);
gboolean mega_ext_client_open_previous(MEGAExt *mega_ext, const gchar *path);
gboolean mega_ext_client_backup(MEGAExt* mega_ext, const gchar* path);
gboolean mega_ext_client_sync(MEGAExt* mega_ext, const gchar* path);
void mega_ext_client_disconnect(MEGAExt* mega_ext);
#endif
