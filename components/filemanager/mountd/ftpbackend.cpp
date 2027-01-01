// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "ftpbackend.h"

#include "base/i18n.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sstream>

using bayu::i18n::tr;

namespace {

constexpr int kDefaultFtpPort = 21;
constexpr int kSocketTimeoutSec = 15;

void setSocketTimeout(int fd)
{
    struct timeval tv {kSocketTimeoutSec, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

int monthNumber(const std::string &mon)
{
    static const char *kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    for (int i = 0; i < 12; ++i) {
        if (mon == kMonths[i])
            return i;
    }
    return -1;
}

std::string trimCrLf(std::string s)
{
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n'))
        s.pop_back();
    return s;
}

} // namespace

FtpBackend::FtpBackend(const RemoteUrl &url)
    : m_url(url)
{
}

FtpBackend::~FtpBackend()
{
    closeControl();
}

void FtpBackend::closeControl()
{
    if (m_ctrl >= 0) {
        ::send(m_ctrl, "QUIT\r\n", 6, MSG_NOSIGNAL);
        ::close(m_ctrl);
        m_ctrl = -1;
    }
    m_ctrlBuf.clear();
}

int FtpBackend::openTcp(const std::string &host, int port)
{
    struct addrinfo hints {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    const std::string portStr = std::to_string(port);
    struct addrinfo *res = nullptr;
    if (::getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0)
        return -1;

    int fd = -1;
    for (struct addrinfo *it = res; it; it = it->ai_next) {
        fd = ::socket(it->ai_family, it->ai_socktype | SOCK_CLOEXEC, it->ai_protocol);
        if (fd < 0)
            continue;
        setSocketTimeout(fd);
        if (::connect(fd, it->ai_addr, it->ai_addrlen) == 0)
            break;
        ::close(fd);
        fd = -1;
    }
    ::freeaddrinfo(res);
    return fd;
}

FtpBackend::Reply FtpBackend::readReply()
{
    Reply reply;
    if (m_ctrl < 0)
        return reply;

    int expectedCode = -1;
    while (true) {
        const size_t nl = m_ctrlBuf.find('\n');
        if (nl == std::string::npos) {
            char buf[4096];
            const ssize_t n = ::recv(m_ctrl, buf, sizeof(buf), 0);
            if (n <= 0) {
                closeControl();
                return {};
            }
            m_ctrlBuf.append(buf, size_t(n));
            continue;
        }
        std::string line = trimCrLf(m_ctrlBuf.substr(0, nl));
        m_ctrlBuf.erase(0, nl + 1);
        reply.text += (reply.text.empty() ? "" : "\n") + line;

        if (line.size() >= 4 && std::isdigit(static_cast<unsigned char>(line[0]))
            && std::isdigit(static_cast<unsigned char>(line[1]))
            && std::isdigit(static_cast<unsigned char>(line[2]))) {
            const int code = std::atoi(line.substr(0, 3).c_str());
            if (line[3] == '-') {
                expectedCode = code;
                continue;
            }
            if (line[3] == ' ' && (expectedCode < 0 || code == expectedCode)) {
                reply.code = code;
                return reply;
            }
        }
    }
}

FtpBackend::Reply FtpBackend::command(const std::string &cmd)
{
    if (m_ctrl < 0)
        return {};
    const std::string wire = cmd + "\r\n";
    size_t sent = 0;
    while (sent < wire.size()) {
        const ssize_t n = ::send(m_ctrl, wire.data() + sent, wire.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            closeControl();
            return {};
        }
        sent += size_t(n);
    }
    return readReply();
}

int FtpBackend::openPassiveData()
{
    // Prefer EPSV (IPv4/IPv6 safe).
    Reply epsv = command("EPSV");
    if (epsv.code == 229) {
        const size_t open = epsv.text.find('(');
        const size_t close = epsv.text.find(')', open == std::string::npos ? 0 : open);
        if (open != std::string::npos && close != std::string::npos && close > open + 4) {
            const std::string inside = epsv.text.substr(open + 1, close - open - 1);
            const char delim = inside[0];
            size_t p1 = inside.find(delim, 1);
            size_t p2 = p1 == std::string::npos ? std::string::npos : inside.find(delim, p1 + 1);
            size_t p3 = p2 == std::string::npos ? std::string::npos : inside.find(delim, p2 + 1);
            if (p2 != std::string::npos && p3 != std::string::npos) {
                const int port = std::atoi(inside.substr(p2 + 1, p3 - p2 - 1).c_str());
                if (port > 0 && port < 65536)
                    return openTcp(m_url.host, port);
            }
        }
    }

    // Fallback to PASV.
    Reply pasv = command("PASV");
    if (pasv.code != 227)
        return -1;
    const size_t open = pasv.text.find('(');
    const size_t close = pasv.text.find(')', open == std::string::npos ? 0 : open);
    if (open == std::string::npos || close == std::string::npos)
        return -1;
    int h1, h2, h3, h4, p1, p2;
    const std::string inside = pasv.text.substr(open + 1, close - open - 1);
    if (std::sscanf(inside.c_str(), "%d,%d,%d,%d,%d,%d", &h1, &h2, &h3, &h4, &p1, &p2) != 6)
        return -1;
    const std::string ip = std::to_string(h1) + "." + std::to_string(h2) + "." + std::to_string(h3) + "."
            + std::to_string(h4);
    return openTcp(ip, p1 * 256 + p2);
}

bool FtpBackend::readAllData(int fd, std::string *out)
{
    char buf[8192];
    while (true) {
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            return true;
        out->append(buf, size_t(n));
    }
}

ConnectResult FtpBackend::connect(const Credentials &credentials)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_credentials = credentials;
    closeControl();

    const int port = m_url.port > 0 ? m_url.port : kDefaultFtpPort;
    m_ctrl = openTcp(m_url.host, port);
    if (m_ctrl < 0) {
        return {ConnectResult::Failed, tr("Could not connect to the FTP server.")};
    }

    Reply banner = readReply();
    if (banner.code != 220) {
        closeControl();
        return {ConnectResult::Failed, tr("The server did not send an FTP greeting.")};
    }

    const bool anon = credentials.anonymous || (credentials.user.empty() && m_url.user.empty());
    const std::string user = anon ? "anonymous" : (!credentials.user.empty() ? credentials.user : m_url.user);
    const std::string pass = anon ? "bayu@localhost"
                                  : (!credentials.password.empty() ? credentials.password : m_url.password);

    Reply userReply = command("USER " + user);
    if (userReply.code == 331) {
        Reply passReply = command("PASS " + pass);
        if (passReply.code != 230) {
            closeControl();
            ConnectResult need;
            need.status = ConnectResult::NeedPassword;
            need.anonymousAllowed = true;
            need.message = tr("Authentication failed.");
            return need;
        }
    } else if (userReply.code != 230) {
        closeControl();
        ConnectResult need;
        need.status = ConnectResult::NeedPassword;
        need.anonymousAllowed = true;
        need.message = userReply.text;
        return need;
    }

    command("TYPE I");
    Reply pwd = command("PWD");
    if (pwd.code == 257) {
        const size_t q1 = pwd.text.find('"');
        const size_t q2 = q1 == std::string::npos ? std::string::npos : pwd.text.find('"', q1 + 1);
        if (q1 != std::string::npos && q2 != std::string::npos)
            m_home = normalizePath(pwd.text.substr(q1 + 1, q2 - q1 - 1));
    }
    return {ConnectResult::Connected, {}};
}

bool FtpBackend::ensureConnected()
{
    if (m_ctrl >= 0)
        return true;
    return connect(m_credentials).status == ConnectResult::Connected;
}

std::string FtpBackend::initialPath() const
{
    return m_home;
}

std::string FtpBackend::normalizePath(const std::string &path)
{
    if (path.empty())
        return "/";
    std::string out = path.front() == '/' ? path : "/" + path;
    while (out.size() > 1 && out.back() == '/')
        out.pop_back();
    return out;
}

std::string FtpBackend::parentDir(const std::string &path)
{
    const std::string norm = normalizePath(path);
    const size_t slash = norm.rfind('/');
    if (slash == std::string::npos || slash == 0)
        return "/";
    return norm.substr(0, slash);
}

std::string FtpBackend::baseName(const std::string &path)
{
    const std::string norm = normalizePath(path);
    if (norm == "/")
        return {};
    const size_t slash = norm.rfind('/');
    return slash == std::string::npos ? norm : norm.substr(slash + 1);
}

int FtpBackend::ftpErrno(int code)
{
    if (code == 550)
        return -ENOENT;
    if (code == 530 || code == 553)
        return -EACCES;
    if (code == 552 || code == 452)
        return -ENOSPC;
    return -EIO;
}

bool FtpBackend::parseUnixListLine(const std::string &line, DirectoryEntry *entry)
{
    // Typical Unix ls -l format:
    // drwxr-xr-x 2 user group 4096 Dec 29 12:34 dirname
    // -rw-r--r-- 1 user group 1234 Dec 29  2025 file name.txt
    if (line.size() < 10)
        return false;
    const char typeChar = line[0];
    if (typeChar != '-' && typeChar != 'd' && typeChar != 'l')
        return false;

    std::istringstream iss(line);
    std::string perms, links, owner, group, sizeStr, mon, day, yearOrTime;
    if (!(iss >> perms >> links >> owner >> group >> sizeStr >> mon >> day >> yearOrTime))
        return false;
    std::string name;
    std::getline(iss, name);
    while (!name.empty() && name.front() == ' ')
        name.erase(name.begin());
    name = trimCrLf(name);
    if (name.empty() || name == "." || name == "..")
        return false;

    if (typeChar == 'l') {
        const size_t arrow = name.find(" -> ");
        if (arrow != std::string::npos)
            name = name.substr(0, arrow);
    }

    entry->name = name;
    entry->st = {};
    mode_t mode = 0;
    if (perms.size() >= 10) {
        if (perms[1] == 'r') mode |= S_IRUSR;
        if (perms[2] == 'w') mode |= S_IWUSR;
        if (perms[3] == 'x' || perms[3] == 's') mode |= S_IXUSR;
        if (perms[4] == 'r') mode |= S_IRGRP;
        if (perms[5] == 'w') mode |= S_IWGRP;
        if (perms[6] == 'x' || perms[6] == 's') mode |= S_IXGRP;
        if (perms[7] == 'r') mode |= S_IROTH;
        if (perms[8] == 'w') mode |= S_IWOTH;
        if (perms[9] == 'x' || perms[9] == 't') mode |= S_IXOTH;
    }
    if (typeChar == 'd')
        entry->st.st_mode = S_IFDIR | (mode ? mode : 0755);
    else if (typeChar == 'l')
        entry->st.st_mode = S_IFLNK | (mode ? mode : 0777);
    else
        entry->st.st_mode = S_IFREG | (mode ? mode : 0644);
    entry->st.st_nlink = typeChar == 'd' ? 2 : 1;
    entry->st.st_size = std::strtoll(sizeStr.c_str(), nullptr, 10);

    const int m = monthNumber(mon);
    if (m >= 0) {
        const time_t now = ::time(nullptr);
        struct tm tm {};
        ::localtime_r(&now, &tm);
        tm.tm_mon = m;
        tm.tm_mday = std::atoi(day.c_str());
        const size_t colon = yearOrTime.find(':');
        if (colon != std::string::npos) {
            tm.tm_hour = std::atoi(yearOrTime.substr(0, colon).c_str());
            tm.tm_min = std::atoi(yearOrTime.substr(colon + 1).c_str());
            tm.tm_sec = 0;
        } else {
            tm.tm_year = std::atoi(yearOrTime.c_str()) - 1900;
            tm.tm_hour = 0;
            tm.tm_min = 0;
            tm.tm_sec = 0;
        }
        entry->st.st_mtime = ::mktime(&tm);
        entry->st.st_atime = entry->st.st_mtime;
        entry->st.st_ctime = entry->st.st_mtime;
    }
    return true;
}

int FtpBackend::list(const std::string &path, std::vector<DirectoryEntry> *entries)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!ensureConnected())
        return -EIO;
    const std::string norm = normalizePath(path);
    const int dataFd = openPassiveData();
    if (dataFd < 0)
        return -EIO;
    Reply cmd = command("LIST " + norm);
    if (cmd.code != 150 && cmd.code != 125) {
        ::close(dataFd);
        return ftpErrno(cmd.code);
    }
    std::string body;
    const bool ok = readAllData(dataFd, &body);
    ::close(dataFd);
    Reply done = readReply();
    if (!ok || (done.code != 226 && done.code != 250))
        return ftpErrno(done.code);

    entries->clear();
    std::istringstream iss(body);
    std::string line;
    while (std::getline(iss, line)) {
        DirectoryEntry entry;
        if (parseUnixListLine(trimCrLf(line), &entry))
            entries->push_back(std::move(entry));
    }
    return 0;
}

int FtpBackend::stat(const std::string &path, struct stat *st)
{
    const std::string norm = normalizePath(path);
    if (norm == "/") {
        *st = {};
        st->st_mode = S_IFDIR | 0755;
        st->st_nlink = 2;
        return 0;
    }

    std::vector<DirectoryEntry> siblings;
    const int rc = list(parentDir(norm), &siblings);
    if (rc != 0)
        return rc;
    const std::string wanted = baseName(norm);
    for (const DirectoryEntry &entry : siblings) {
        if (entry.name == wanted) {
            *st = entry.st;
            return 0;
        }
    }
    return -ENOENT;
}

int FtpBackend::open(const std::string &path, int flags, mode_t, uint64_t *handle)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!ensureConnected())
        return -EIO;

    OpenFile file;
    file.path = normalizePath(path);
    file.writable = (flags & O_ACCMODE) != O_RDONLY;
    const bool truncate = (flags & O_TRUNC) != 0;
    const bool create = (flags & O_CREAT) != 0;

    if (!truncate) {
        const int dataFd = openPassiveData();
        if (dataFd < 0)
            return -EIO;
        Reply cmd = command("RETR " + file.path);
        if (cmd.code == 150 || cmd.code == 125) {
            std::string body;
            const bool ok = readAllData(dataFd, &body);
            ::close(dataFd);
            Reply done = readReply();
            if (!ok || (done.code != 226 && done.code != 250))
                return ftpErrno(done.code);
            file.data.assign(body.begin(), body.end());
        } else {
            ::close(dataFd);
            if (!(create && cmd.code == 550))
                return ftpErrno(cmd.code);
            file.dirty = true;
        }
    } else {
        file.dirty = true;
    }

    const uint64_t id = m_nextHandle++;
    m_handles.emplace_back(id, std::move(file));
    *handle = id;
    return 0;
}

int FtpBackend::read(uint64_t handle, char *buffer, size_t size, off_t offset)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = std::find_if(m_handles.begin(), m_handles.end(),
                           [handle](const auto &pair) { return pair.first == handle; });
    if (it == m_handles.end())
        return -EBADF;
    const auto &data = it->second.data;
    if (offset < 0 || size_t(offset) >= data.size())
        return 0;
    const size_t n = std::min(size, data.size() - size_t(offset));
    std::memcpy(buffer, data.data() + offset, n);
    return int(n);
}

int FtpBackend::write(uint64_t handle, const char *buffer, size_t size, off_t offset)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = std::find_if(m_handles.begin(), m_handles.end(),
                           [handle](const auto &pair) { return pair.first == handle; });
    if (it == m_handles.end())
        return -EBADF;
    if (offset < 0)
        return -EINVAL;
    OpenFile &file = it->second;
    const size_t end = size_t(offset) + size;
    if (end > file.data.size())
        file.data.resize(end, 0);
    std::memcpy(file.data.data() + offset, buffer, size);
    file.dirty = true;
    return int(size);
}

int FtpBackend::flush(uint64_t handle)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = std::find_if(m_handles.begin(), m_handles.end(),
                           [handle](const auto &pair) { return pair.first == handle; });
    if (it == m_handles.end())
        return -EBADF;
    OpenFile &file = it->second;
    if (!file.writable || !file.dirty)
        return 0;
    if (!ensureConnected())
        return -EIO;
    const int dataFd = openPassiveData();
    if (dataFd < 0)
        return -EIO;
    Reply cmd = command("STOR " + file.path);
    if (cmd.code != 150 && cmd.code != 125) {
        ::close(dataFd);
        return ftpErrno(cmd.code);
    }
    size_t sent = 0;
    bool ok = true;
    while (sent < file.data.size()) {
        const ssize_t n = ::send(dataFd, file.data.data() + sent, file.data.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            ok = false;
            break;
        }
        sent += size_t(n);
    }
    ::close(dataFd);
    Reply done = readReply();
    if (!ok || (done.code != 226 && done.code != 250))
        return ftpErrno(done.code);
    file.dirty = false;
    return 0;
}

int FtpBackend::release(uint64_t handle)
{
    const int rc = flush(handle);
    std::lock_guard<std::mutex> lock(m_mutex);
    std::erase_if(m_handles, [handle](const auto &pair) { return pair.first == handle; });
    return rc;
}

int FtpBackend::truncate(const std::string &path, off_t size, const uint64_t *handle)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (handle) {
        auto it = std::find_if(m_handles.begin(), m_handles.end(),
                               [handle](const auto &pair) { return pair.first == *handle; });
        if (it == m_handles.end())
            return -EBADF;
        it->second.data.resize(size_t(std::max<off_t>(0, size)), 0);
        it->second.dirty = true;
        return 0;
    }
    (void)path;
    return size == 0 ? 0 : -ENOTSUP;
}

int FtpBackend::remove(const std::string &path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!ensureConnected())
        return -EIO;
    Reply r = command("DELE " + normalizePath(path));
    return r.code == 250 ? 0 : ftpErrno(r.code);
}

int FtpBackend::makeDirectory(const std::string &path, mode_t)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!ensureConnected())
        return -EIO;
    Reply r = command("MKD " + normalizePath(path));
    return (r.code == 257 || r.code == 250) ? 0 : ftpErrno(r.code);
}

int FtpBackend::removeDirectory(const std::string &path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!ensureConnected())
        return -EIO;
    Reply r = command("RMD " + normalizePath(path));
    return r.code == 250 ? 0 : ftpErrno(r.code);
}

int FtpBackend::rename(const std::string &from, const std::string &to, unsigned)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!ensureConnected())
        return -EIO;
    Reply r1 = command("RNFR " + normalizePath(from));
    if (r1.code != 350)
        return ftpErrno(r1.code);
    Reply r2 = command("RNTO " + normalizePath(to));
    return r2.code == 250 ? 0 : ftpErrno(r2.code);
}

int FtpBackend::setMode(const std::string &, mode_t) { return -ENOTSUP; }
int FtpBackend::setTimes(const std::string &, const struct timespec[2]) { return -ENOTSUP; }
int FtpBackend::readLink(const std::string &, std::string *) { return -ENOTSUP; }
int FtpBackend::makeLink(const std::string &, const std::string &) { return -ENOTSUP; }

int FtpBackend::statfs(const std::string &, struct statvfs *st)
{
    *st = {};
    st->f_bsize = 4096;
    st->f_frsize = 4096;
    st->f_namemax = 255;
    return 0;
}
