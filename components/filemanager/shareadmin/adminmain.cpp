// SPDX-License-Identifier: BSD-3-Clause
// bayu-share-admin: Samba sharing for bayu-filemanager, as root through pkexec.
//
//   pkexec /usr/libexec/bayu-share-admin enable --user NAME
//   pkexec /usr/libexec/bayu-share-admin disable --user NAME
//   pkexec /usr/libexec/bayu-share-admin password --user NAME   (password on stdin)
//   /usr/libexec/bayu-share-admin status
//
// Writes only /etc/samba/bayu-share.conf, and includes it from [global] in
// /etc/samba/smb.conf. Shares /srv/bayu-share, never /home or /.

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

constexpr const char* kBaseDir = "/srv/bayu-share";
constexpr const char* kPublicDir = "/srv/bayu-share/publik";
constexpr const char* kPrivateDir = "/srv/bayu-share/private";
constexpr const char* kShareConf = "/etc/samba/bayu-share.conf";
constexpr const char* kSmbConf = "/etc/samba/smb.conf";
constexpr const char* kInclude = "include = /etc/samba/bayu-share.conf";

int run(const std::string& program, const std::vector<std::string>& args, const std::string& input,
        std::string* output)
{
    int in[2], out[2];
    if (::pipe(in) != 0 || ::pipe(out) != 0)
        return -1;
    const pid_t pid = ::fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        ::dup2(in[0], STDIN_FILENO);
        ::dup2(out[1], STDOUT_FILENO);
        ::dup2(out[1], STDERR_FILENO);
        ::close(in[1]);
        ::close(out[0]);
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(program.c_str()));
        for (const std::string& arg : args)
            argv.push_back(const_cast<char*>(arg.c_str()));
        argv.push_back(nullptr);
        ::execvp(program.c_str(), argv.data());
        _exit(127);
    }
    ::close(in[0]);
    ::close(out[1]);
    if (!input.empty()) {
        size_t sent = 0;
        while (sent < input.size()) {
            const ssize_t n = ::write(in[1], input.data() + sent, input.size() - sent);
            if (n <= 0)
                break;
            sent += size_t(n);
        }
    }
    ::close(in[1]);

    char buffer[512];
    ssize_t n;
    while ((n = ::read(out[0], buffer, sizeof(buffer))) > 0)
        output->append(buffer, size_t(n));
    ::close(out[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string trimmed(std::string text)
{
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
        text.pop_back();
    size_t start = 0;
    while (start < text.size() && (text[start] == ' ' || text[start] == '\n'))
        ++start;
    return text.substr(start);
}

bool haveCommand(const std::string& name)
{
    std::string found;
    return run("sh", {"-c", "command -v " + name + " >/dev/null 2>&1"}, {}, &found) == 0;
}

int fail(const std::string& message)
{
    std::cout << "error " << message << std::endl;
    return 1;
}

std::string userFromArguments(int argc, char** argv)
{
    for (int i = 2; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--user") == 0)
            return argv[i + 1];
    }
    const char* uid = std::getenv("PKEXEC_UID");
    if (!uid)
        return {};
    std::string out;
    if (run("id", {"-nu", uid}, {}, &out) != 0)
        return {};
    return trimmed(out);
}

bool validUserName(const std::string& name)
{
    if (name.empty() || name.size() > 32)
        return false;
    for (char c : name) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                || c == '_' || c == '-' || c == '.';
        if (!ok)
            return false;
    }
    return true;
}

bool ensureDirectories(uid_t uid, gid_t gid, std::string* error)
{
    const std::pair<const char*, mode_t> dirs[] = {
        {kBaseDir, 0755},
        {kPublicDir, 0755},
        {kPrivateDir, 0700},
    };
    for (const auto& [path, mode] : dirs) {
        if (::mkdir(path, mode) != 0 && errno != EEXIST) {
            *error = std::string("Could not create ") + path + ": " + std::strerror(errno);
            return false;
        }
        ::chown(path, uid, gid);
        ::chmod(path, mode);
    }
    return true;
}

bool writeWholeFile(const std::string& path, const std::string& text, std::string* error)
{
    const std::string temporary = path + ".bayu.tmp";
    const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        *error = "Could not write " + temporary + ": " + std::strerror(errno);
        return false;
    }
    size_t sent = 0;
    while (sent < text.size()) {
        const ssize_t n = ::write(fd, text.data() + sent, text.size() - sent);
        if (n <= 0) {
            ::close(fd);
            *error = "Could not write " + temporary + ": " + std::strerror(errno);
            return false;
        }
        sent += size_t(n);
    }
    ::close(fd);
    if (::rename(temporary.c_str(), path.c_str()) != 0) {
        *error = "Could not replace " + path + ": " + std::strerror(errno);
        return false;
    }
    return true;
}

bool writeShareConfig(const std::string& user, std::string* error)
{
    // Guests read publik; private needs the account. Both are read only.
    const std::string text = "# Generated by bayu-filemanager. Do not edit.\n"
                             "[publik]\n"
                             "   comment = " + user + " - Publik (baca saja)\n"
                             "   path = " + kPublicDir + "\n"
                             "   browseable = yes\n"
                             "   read only = yes\n"
                             "   guest ok = yes\n"
                             "   guest only = yes\n"
                             "   create mask = 0644\n"
                             "   directory mask = 0755\n"
                             "\n"
                             "[private]\n"
                             "   comment = " + user + " - Privat (baca saja, kata sandi)\n"
                             "   path = " + kPrivateDir + "\n"
                             "   browseable = yes\n"
                             "   read only = yes\n"
                             "   guest ok = no\n"
                             "   valid users = " + user + "\n"
                             "   create mask = 0600\n"
                             "   directory mask = 0700\n";
    return writeWholeFile(kShareConf, text, error);
}

// The include goes into [global], which is where smb.conf's own settings are.
bool ensureInclude(std::string* error)
{
    struct stat st;
    std::string text;
    if (::stat(kSmbConf, &st) == 0) {
        FILE* file = std::fopen(kSmbConf, "r");
        if (!file) {
            *error = std::string("Could not read ") + kSmbConf + ": " + std::strerror(errno);
            return false;
        }
        char buffer[4096];
        size_t n;
        while ((n = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
            text.append(buffer, n);
        std::fclose(file);
        if (text.find("bayu-share.conf") != std::string::npos)
            return true;
    } else {
        text = "[global]\n"
               "   workgroup = WORKGROUP\n"
               "   server string = Bayu\n"
               "   security = user\n"
               "   map to guest = Bad User\n"
               "   server min protocol = SMB2\n";
    }

    const size_t global = text.find("[global]");
    if (global == std::string::npos)
        text = "[global]\n   " + std::string(kInclude) + "\n" + text;
    else {
        const size_t lineEnd = text.find('\n', global);
        const size_t at = lineEnd == std::string::npos ? text.size() : lineEnd + 1;
        text.insert(at, std::string("   ") + kInclude + "\n");
    }
    return writeWholeFile(kSmbConf, text, error);
}

// /srv is not labelled for Samba on SELinux systems.
void relabelSamba()
{
    std::string ignored;
    if (haveCommand("chcon"))
        run("chcon", {"-R", "-t", "samba_share_t", kBaseDir}, {}, &ignored);
}

bool startService(std::string* error)
{
    std::string output;
    if (!haveCommand("systemctl"))
        return true;
    for (const char* unit : {"smb", "smbd"}) {
        if (run("systemctl", {"enable", "--now", unit}, {}, &output) == 0) {
            run("systemctl", {"restart", unit}, {}, &output);
            return true;
        }
    }
    *error = "Could not start Samba: " + trimmed(output);
    return false;
}

bool stopService(std::string* error)
{
    std::string output;
    if (!haveCommand("systemctl"))
        return true;
    for (const char* unit : {"smb", "smbd"}) {
        if (run("systemctl", {"disable", "--now", unit}, {}, &output) == 0)
            return true;
    }
    *error = "Could not stop Samba: " + trimmed(output);
    return false;
}

// 445/139 for smbd, 137/138 for the name service.
bool openFirewall(std::string* error)
{
    std::string output;
    if (haveCommand("firewall-cmd")) {
        if (run("firewall-cmd", {"--permanent", "--add-service=samba"}, {}, &output) != 0
            && run("firewall-cmd", {"--permanent", "--add-port=445/tcp"}, {}, &output) != 0) {
            *error = "Could not open the firewall: " + trimmed(output);
            return false;
        }
        run("firewall-cmd", {"--reload"}, {}, &output);
        return true;
    }
    if (haveCommand("ufw")) {
        if (run("ufw", {"allow", "Samba"}, {}, &output) != 0) {
            *error = "Could not open the firewall: " + trimmed(output);
            return false;
        }
    }
    return true;
}

bool isActive()
{
    std::string output;
    if (!haveCommand("systemctl"))
        return false;
    return run("systemctl", {"is-active", "--quiet", "smb"}, {}, &output) == 0
            || run("systemctl", {"is-active", "--quiet", "smbd"}, {}, &output) == 0;
}

int setPassword(const std::string& user, const std::string& password)
{
    if (password.empty())
        return fail("The password is empty.");
    std::string output;
    const std::string twice = password + "\n" + password + "\n";
    if (run("smbpasswd", {"-a", "-s", user}, twice, &output) != 0) {
        // Never echo the password; only what smbpasswd said.
        return fail("Could not set the Samba password: " + trimmed(output));
    }
    run("smbpasswd", {"-e", user}, {}, &output);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
        return fail("Usage: bayu-share-admin status|enable|disable|password");

    const std::string action = argv[1];
    if (action == "status") {
        std::cout << "active " << (isActive() ? 1 : 0) << std::endl;
        return 0;
    }

    const std::string user = userFromArguments(argc, argv);
    if (!validUserName(user))
        return fail("A valid user name is required.");

    // Everything below changes the system.
    if (::geteuid() != 0)
        return fail("Run this through pkexec.");

    std::string output;
    if (run("id", {"-u", user}, {}, &output) != 0)
        return fail("No such user: " + user);
    const uid_t uid = uid_t(std::strtol(trimmed(output).c_str(), nullptr, 10));

    if (action == "password") {
        std::string password;
        std::getline(std::cin, password);
        return setPassword(user, password);
    }
    if (action == "disable") {
        std::string error;
        if (!stopService(&error))
            return fail(error);
        std::cout << "ok disabled" << std::endl;
        return 0;
    }
    if (action != "enable")
        return fail("Unknown action: " + action);

    std::string error;
    if (!ensureDirectories(uid, gid_t(uid), &error) || !writeShareConfig(user, &error)
        || !ensureInclude(&error))
        return fail(error);
    relabelSamba();
    if (!openFirewall(&error))
        return fail(error);
    if (!startService(&error))
        return fail(error);

    std::cout << "ok enabled" << std::endl;
    return 0;
}
