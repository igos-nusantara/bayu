#ifndef RENAMENOREPLACE_H
#define RENAMENOREPLACE_H

#include <string>

namespace fileops {

// Moves from to to within one filesystem, never replacing an existing to.
// Returns 0, or the errno that explains the failure (EEXIST when to exists).
//
// renameat2(RENAME_NOREPLACE) is tried first. Filesystems that refuse the
// flag (ntfs-3g and other FUSE filesystems, some network filesystems fail
// with EINVAL, ENOSYS or EOPNOTSUPP) fall back to link()+unlink() for files,
// and to rename() after checking that to does not exist for folders and for
// filesystems without hard links.
int renameNoReplace(const std::string &from, const std::string &to);

// For tests: replaces the renameat2 call; nullptr restores the system call.
using RenameAt2Function = int (*)(int olddirfd, const char *oldpath, int newdirfd, const char *newpath,
                                  unsigned int flags);
void setRenameAt2ForTesting(RenameAt2Function function);

} // namespace fileops

#endif // RENAMENOREPLACE_H
