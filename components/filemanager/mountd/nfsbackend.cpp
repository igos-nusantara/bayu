// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "nfsbackend.h"

#include "base/i18n.h"

#include <nfsc/libnfs.h>
#include <nfsc/libnfs-raw-nfs.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/time.h>

using bayu::i18n::format;
using bayu::i18n::tr;

namespace {

void copyStat64(const struct nfs_stat_64 &src, struct stat *dst)
{
    *dst = {};
    dst->st_dev = src.nfs_dev;
    dst->st_ino = src.nfs_ino;
    dst->st_mode = static_cast<mode_t>(src.nfs_mode);
    dst->st_nlink = static_cast<nlink_t>(src.nfs_nlink);
    dst->st_uid = static_cast<uid_t>(src.nfs_uid);
    dst->st_gid = static_cast<gid_t>(src.nfs_gid);
    dst->st_rdev = src.nfs_rdev;
    dst->st_size = static_cast<off_t>(src.nfs_size);
    dst->st_blksize = static_cast<blksize_t>(src.nfs_blksize);
    dst->st_blocks = static_cast<blkcnt_t>(src.nfs_blocks);
    dst->st_atime = static_cast<time_t>(src.nfs_atime);
    dst->st_mtime = static_cast<time_t>(src.nfs_mtime);
    dst->st_ctime = static_cast<time_t>(src.nfs_ctime);
}

mode_t nfsTypeToMode(uint32_t type)
{
    switch (type) {
    case NF3DIR: return S_IFDIR;
    case NF3LNK: return S_IFLNK;
    case NF3BLK: return S_IFBLK;
    case NF3CHR: return S_IFCHR;
    case NF3FIFO: return S_IFIFO;
    case NF3SOCK: return S_IFSOCK;
    default: return S_IFREG;
    }
}

} // namespace

NfsBackend::NfsBackend(const RemoteUrl &url)
    : m_url(url)
{
}

NfsBackend::~NfsBackend()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_nfs) {
        for (const auto &entry : m_handles)
            ::nfs_close(m_nfs, entry.second);
        m_handles.clear();
        ::nfs_destroy_context(m_nfs);
        m_nfs = nullptr;
    }
}

std::string NfsBackend::normalizePath(const std::string &path)
{
    if (path.empty())
        return "/";
    return path.front() == '/' ? path : "/" + path;
}

struct nfsfh *NfsBackend::findHandle(uint64_t handle) const
{
    auto it = std::find_if(m_handles.begin(), m_handles.end(),
                           [handle](const auto &pair) { return pair.first == handle; });
    return it == m_handles.end() ? nullptr : it->second;
}

ConnectResult NfsBackend::connect(const Credentials &)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_nfs) {
        ::nfs_destroy_context(m_nfs);
        m_nfs = nullptr;
    }

    m_nfs = ::nfs_init_context();
    if (!m_nfs)
        return {ConnectResult::Failed, tr("Could not initialize libnfs context.")};

    const std::string exportPath = m_url.path.empty() ? "/" : normalizePath(m_url.path);
    const int rc = ::nfs_mount(m_nfs, m_url.host.c_str(), exportPath.c_str());
    if (rc != 0) {
        const std::string err = ::nfs_get_error(m_nfs);
        ::nfs_destroy_context(m_nfs);
        m_nfs = nullptr;
        return {ConnectResult::Failed,
                format(tr("Could not mount NFS export: {error}"), {{"error", err}})};
    }
    return {ConnectResult::Connected, {}};
}

std::string NfsBackend::initialPath() const
{
    return "/";
}

int NfsBackend::stat(const std::string &path, struct stat *st)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_nfs)
        return -EIO;
    struct nfs_stat_64 nfsSt {};
    const int rc = ::nfs_lstat64(m_nfs, normalizePath(path).c_str(), &nfsSt);
    if (rc < 0)
        return rc;
    copyStat64(nfsSt, st);
    return 0;
}

int NfsBackend::list(const std::string &path, std::vector<DirectoryEntry> *entries)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_nfs)
        return -EIO;
    struct nfsdir *dir = nullptr;
    const int rc = ::nfs_opendir(m_nfs, normalizePath(path).c_str(), &dir);
    if (rc < 0)
        return rc;

    entries->clear();
    while (struct nfsdirent *de = ::nfs_readdir(m_nfs, dir)) {
        if (!de->name || std::strcmp(de->name, ".") == 0 || std::strcmp(de->name, "..") == 0)
            continue;
        DirectoryEntry entry;
        entry.name = de->name;
        entry.st.st_ino = de->inode;
        entry.st.st_mode = (de->mode & S_IFMT) ? static_cast<mode_t>(de->mode)
                                               : (nfsTypeToMode(de->type) | static_cast<mode_t>(de->mode));
        entry.st.st_size = static_cast<off_t>(de->size);
        entry.st.st_uid = de->uid;
        entry.st.st_gid = de->gid;
        entry.st.st_nlink = de->nlink;
        entry.st.st_atime = de->atime.tv_sec;
        entry.st.st_mtime = de->mtime.tv_sec;
        entry.st.st_ctime = de->ctime.tv_sec;
        entries->push_back(std::move(entry));
    }
    ::nfs_closedir(m_nfs, dir);
    return 0;
}

int NfsBackend::open(const std::string &path, int flags, mode_t mode, uint64_t *handle)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_nfs)
        return -EIO;
    struct nfsfh *fh = nullptr;
    const int rc = ::nfs_open2(m_nfs, normalizePath(path).c_str(), flags, static_cast<int>(mode), &fh);
    if (rc < 0)
        return rc;
    const uint64_t id = m_nextHandle++;
    m_handles.emplace_back(id, fh);
    *handle = id;
    return 0;
}

int NfsBackend::read(uint64_t handle, char *buffer, size_t size, off_t offset)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    struct nfsfh *fh = findHandle(handle);
    if (!m_nfs || !fh)
        return -EBADF;
    return ::nfs_pread(m_nfs, fh, static_cast<uint64_t>(std::max<off_t>(0, offset)),
                       static_cast<uint64_t>(size), buffer);
}

int NfsBackend::write(uint64_t handle, const char *buffer, size_t size, off_t offset)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    struct nfsfh *fh = findHandle(handle);
    if (!m_nfs || !fh)
        return -EBADF;
    return ::nfs_pwrite(m_nfs, fh, static_cast<uint64_t>(std::max<off_t>(0, offset)),
                        static_cast<uint64_t>(size), buffer);
}

int NfsBackend::flush(uint64_t handle)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    struct nfsfh *fh = findHandle(handle);
    if (!m_nfs || !fh)
        return -EBADF;
    return ::nfs_fsync(m_nfs, fh);
}

int NfsBackend::release(uint64_t handle)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    struct nfsfh *fh = findHandle(handle);
    if (!m_nfs || !fh)
        return -EBADF;
    const int rc = ::nfs_close(m_nfs, fh);
    std::erase_if(m_handles, [handle](const auto &pair) { return pair.first == handle; });
    return rc;
}

int NfsBackend::truncate(const std::string &path, off_t size, const uint64_t *handle)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_nfs)
        return -EIO;
    if (handle) {
        struct nfsfh *fh = findHandle(*handle);
        if (!fh)
            return -EBADF;
        return ::nfs_ftruncate(m_nfs, fh, static_cast<uint64_t>(std::max<off_t>(0, size)));
    }
    return ::nfs_truncate(m_nfs, normalizePath(path).c_str(), static_cast<uint64_t>(std::max<off_t>(0, size)));
}

int NfsBackend::remove(const std::string &path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_nfs ? ::nfs_unlink(m_nfs, normalizePath(path).c_str()) : -EIO;
}

int NfsBackend::makeDirectory(const std::string &path, mode_t mode)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_nfs ? ::nfs_mkdir2(m_nfs, normalizePath(path).c_str(), static_cast<int>(mode)) : -EIO;
}

int NfsBackend::removeDirectory(const std::string &path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_nfs ? ::nfs_rmdir(m_nfs, normalizePath(path).c_str()) : -EIO;
}

int NfsBackend::rename(const std::string &from, const std::string &to, unsigned)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_nfs ? ::nfs_rename(m_nfs, normalizePath(from).c_str(), normalizePath(to).c_str()) : -EIO;
}

int NfsBackend::setMode(const std::string &path, mode_t mode)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_nfs ? ::nfs_chmod(m_nfs, normalizePath(path).c_str(), static_cast<int>(mode)) : -EIO;
}

int NfsBackend::setTimes(const std::string &path, const struct timespec times[2])
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_nfs)
        return -EIO;
    struct timeval tv[2] {};
    tv[0].tv_sec = times[0].tv_sec;
    tv[0].tv_usec = times[0].tv_nsec / 1000;
    tv[1].tv_sec = times[1].tv_sec;
    tv[1].tv_usec = times[1].tv_nsec / 1000;
    return ::nfs_utimes(m_nfs, normalizePath(path).c_str(), tv);
}

int NfsBackend::readLink(const std::string &path, std::string *target)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_nfs)
        return -EIO;
    char buf[4096];
    const int rc = ::nfs_readlink(m_nfs, normalizePath(path).c_str(), buf, sizeof(buf) - 1);
    if (rc < 0)
        return rc;
    buf[sizeof(buf) - 1] = '\0';
    *target = buf;
    return 0;
}

int NfsBackend::makeLink(const std::string &target, const std::string &path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_nfs ? ::nfs_symlink(m_nfs, target.c_str(), normalizePath(path).c_str()) : -EIO;
}

int NfsBackend::statfs(const std::string &path, struct statvfs *st)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_nfs)
        return -EIO;
    return ::nfs_statvfs(m_nfs, normalizePath(path).c_str(), st);
}
