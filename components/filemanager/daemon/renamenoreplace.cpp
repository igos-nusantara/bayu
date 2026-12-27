#include "renamenoreplace.h"

#include <atomic>
#include <cerrno>

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fileops {

static std::atomic<RenameAt2Function> s_renameAt2 {nullptr};

void setRenameAt2ForTesting(RenameAt2Function function)
{
    s_renameAt2.store(function);
}

static int callRenameAt2(const char *from, const char *to, unsigned int flags)
{
    if (RenameAt2Function function = s_renameAt2.load())
        return function(AT_FDCWD, from, AT_FDCWD, to, flags);
    return ::renameat2(AT_FDCWD, from, AT_FDCWD, to, flags);
}

// The flag itself is unsupported, as opposed to a real failure of the move.
static bool flagUnsupported(int error)
{
    return error == EINVAL || error == ENOSYS || error == EOPNOTSUPP || error == ENOTSUP;
}

// No hard links here (vfat, exfat, some FUSE filesystems).
static bool linkUnsupported(int error)
{
    return error == EPERM || error == EOPNOTSUPP || error == ENOTSUP || error == ENOSYS || error == EMLINK
        || error == EINVAL;
}

int renameNoReplace(const std::string &from, const std::string &to)
{
    if (callRenameAt2(from.c_str(), to.c_str(), RENAME_NOREPLACE) == 0)
        return 0;

    const int error = errno;
    if (!flagUnsupported(error))
        return error;

    struct stat fromStat;
    if (::lstat(from.c_str(), &fromStat) != 0)
        return errno;

    // A hard link fails on an existing name, so files keep the guarantee.
    if (!S_ISDIR(fromStat.st_mode)) {
        if (::link(from.c_str(), to.c_str()) == 0) {
            ::unlink(from.c_str());
            return 0;
        }

        const int linkError = errno;
        if (!linkUnsupported(linkError))
            return linkError;
    }

    // Best effort: a name created between the check and the rename could be
    // replaced, but the destination is one the user just chose.
    struct stat toStat;
    if (::lstat(to.c_str(), &toStat) == 0)
        return EEXIST;
    if (errno != ENOENT)
        return errno;

    if (::rename(from.c_str(), to.c_str()) != 0)
        return errno;
    return 0;
}

} // namespace fileops
