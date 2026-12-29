// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "backend.h"
#include "remoteurl.h"

#include <mutex>
#include <string>
#include <vector>

// Minimal RFC 959 passive-mode FTP backend over POSIX sockets (no libcurl dep).
class FtpBackend : public Backend
{
public:
    explicit FtpBackend(const RemoteUrl &url);
    ~FtpBackend() override;

    ConnectResult connect(const Credentials &credentials) override;
    std::string initialPath() const override;

    int stat(const std::string &path, struct stat *st) override;
    int list(const std::string &path, std::vector<DirectoryEntry> *entries) override;
    int open(const std::string &path, int flags, mode_t mode, uint64_t *handle) override;
    int read(uint64_t handle, char *buffer, size_t size, off_t offset) override;
    int write(uint64_t handle, const char *buffer, size_t size, off_t offset) override;
    int flush(uint64_t handle) override;
    int release(uint64_t handle) override;
    int truncate(const std::string &path, off_t size, const uint64_t *handle) override;
    int remove(const std::string &path) override;
    int makeDirectory(const std::string &path, mode_t mode) override;
    int removeDirectory(const std::string &path) override;
    int rename(const std::string &from, const std::string &to, unsigned flags) override;
    int setMode(const std::string &path, mode_t mode) override;
    int setTimes(const std::string &path, const struct timespec times[2]) override;
    int readLink(const std::string &path, std::string *target) override;
    int makeLink(const std::string &target, const std::string &path) override;
    int statfs(const std::string &path, struct statvfs *st) override;

private:
    struct OpenFile
    {
        std::string path;
        std::vector<char> data;
        bool writable = false;
        bool dirty = false;
    };

    struct Reply
    {
        int code = 0;
        std::string text;
    };

    int openTcp(const std::string &host, int port);
    Reply readReply();
    Reply command(const std::string &cmd);
    int openPassiveData();
    bool readAllData(int fd, std::string *out);
    bool ensureConnected();
    void closeControl();
    static std::string normalizePath(const std::string &path);
    static std::string parentDir(const std::string &path);
    static std::string baseName(const std::string &path);
    static int ftpErrno(int code);
    static bool parseUnixListLine(const std::string &line, DirectoryEntry *entry);

    RemoteUrl m_url;
    Credentials m_credentials;
    int m_ctrl = -1;
    std::string m_ctrlBuf;
    std::string m_home = "/";
    uint64_t m_nextHandle = 1;
    std::vector<std::pair<uint64_t, OpenFile>> m_handles;
    std::mutex m_mutex;
};
