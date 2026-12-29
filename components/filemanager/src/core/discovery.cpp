// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/discovery.h"

#include "base/event_loop.h"
#include "base/process.h"
#include "base/strings.h"
#include "base/thread_pool.h"

#include <algorithm>
#include <chrono>
#include <set>

namespace fm::discovery {

namespace {

std::string schemeForAvahiType(const std::string &type)
{
    if (type == "_smb._tcp")
        return "smb";
    if (type == "_sftp-ssh._tcp")
        return "sftp";
    if (type == "_ftp._tcp")
        return "ftp";
    if (type == "_nfs._tcp")
        return "nfs";
    return {};
}

int defaultPortForScheme(const std::string &scheme)
{
    if (scheme == "smb")
        return 445;
    if (scheme == "sftp")
        return 22;
    if (scheme == "ftp")
        return 21;
    if (scheme == "nfs")
        return 2049;
    return -1;
}

std::string unescapeAvahi(const std::string &text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 3 < text.size()
            && bayu::base::strings::isAsciiDigit(text[i + 1])
            && bayu::base::strings::isAsciiDigit(text[i + 2])
            && bayu::base::strings::isAsciiDigit(text[i + 3])) {
            const int value = std::atoi(text.substr(i + 1, 3).c_str());
            out.push_back(static_cast<char>(value));
            i += 3;
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string runTool(const std::string &program, const std::vector<std::string> &args, int timeoutSec)
{
    bayu::base::EventLoop loop;
    bayu::base::Process proc(&loop);
    if (!proc.start(program, args))
        return {};
    if (!proc.waitForFinished(std::chrono::seconds(timeoutSec))) {
        proc.kill();
        return {};
    }
    return proc.standardOutput();
}

} // namespace

std::vector<Service> parseAvahiBrowse(const std::string &output)
{
    std::vector<Service> services;
    std::set<std::string> seen;

    for (const std::string &line : bayu::base::strings::split(output, '\n')) {
        // Resolved lines:
        // =;eth0;IPv4;MyNAS;_smb._tcp;local;mynas.local;192.168.1.5;445;""
        if (line.empty() || line[0] != '=')
            continue;
        const auto fields = bayu::base::strings::split(line, ';');
        if (fields.size() < 9)
            continue;
        const std::string scheme = schemeForAvahiType(fields[4]);
        if (scheme.empty())
            continue;
        const std::string &host = !fields[6].empty() ? fields[6] : fields[7];
        if (host.empty())
            continue;
        const int port = std::atoi(fields[8].c_str());
        const bool customPort = port > 0 && port != defaultPortForScheme(scheme);
        const std::string formattedHost = host.find(':') != std::string::npos ? "[" + host + "]" : host;
        const std::string address = scheme + "://" + formattedHost
                + (customPort ? ":" + std::to_string(port) : "") + "/";
        if (!seen.insert(address).second)
            continue;
        services.push_back({unescapeAvahi(fields[3]), scheme, address});
    }
    return services;
}

std::vector<Service> parseSmbtree(const std::string &output)
{
    std::vector<Service> services;
    std::set<std::string> seen;

    for (const std::string &raw : bayu::base::strings::split(output, '\n')) {
        const std::string_view text = bayu::base::strings::trimmed(raw);
        // Share lines look like: \\SERVER\Share   comment
        if (!bayu::base::strings::startsWith(text, "\\\\"))
            continue;
        const std::string_view rest = text.substr(2);
        const size_t slash = rest.find('\\');
        if (slash == std::string_view::npos)
            continue;
        const std::string host(rest.substr(0, slash));
        const size_t end = rest.find_first_of(" \t", slash + 1);
        const std::string share(rest.substr(slash + 1, end == std::string_view::npos ? std::string_view::npos : end - slash - 1));
        if (host.empty() || share.empty() || share.back() == '$')
            continue;
        const std::string address = "smb://" + host + "/" + share;
        if (!seen.insert(address).second)
            continue;
        services.push_back({host + " / " + share, "smb", address});
    }
    return services;
}

void discoverAsync(std::function<void(std::vector<Service>)> done)
{
    bayu::base::runInThread(
            [] {
                std::vector<Service> found = parseAvahiBrowse(runTool("avahi-browse", {"-rtpk"}, 5));
                std::set<std::string> seen;
                for (const Service &s : found)
                    seen.insert(s.address);
                for (Service &s : parseSmbtree(runTool("smbtree", {"-N", "-b"}, 5))) {
                    if (seen.insert(s.address).second)
                        found.push_back(std::move(s));
                }
                return found;
            },
            std::move(done))
            .detach();
}

} // namespace fm::discovery
