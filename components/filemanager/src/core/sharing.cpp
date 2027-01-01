// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/sharing.h"

#include "base/i18n.h"
#include "base/process.h"
#include "base/strings.h"
#include "base/thread_pool.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pwd.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>

using bayu::i18n::format;
using bayu::i18n::tr;

namespace fm::sharing {

namespace {

constexpr const char* kHelper = "/usr/libexec/bayu-share-admin";

struct Answer
{
    int exitCode = -1;
    std::string output;
    std::string error;
};

// The helper's own words, `error <text>`, or what it printed to stderr.
std::string errorFrom(const Answer& answer)
{
    for (const std::string& line : bayu::base::strings::split(answer.output, '\n')) {
        if (line.starts_with("error "))
            return line.substr(6);
    }
    const std::string stderrText = std::string(bayu::base::strings::trimmed(answer.error));
    if (!stderrText.empty())
        return stderrText;
    return format(tr("The share helper failed (exit code {code})."), {{"code", std::to_string(answer.exitCode)}});
}

Answer runHelper(const std::vector<std::string>& arguments)
{
    Answer answer;
    bayu::base::EventLoop loop;
    bayu::base::Process process(&loop);
    process.onFinished = [&answer](int code, bool signal) { answer.exitCode = signal ? -1 : code; };
    if (!process.start(kHelper, arguments)) {
        answer.error = tr("bayu-share-admin is not installed.");
        return answer;
    }
    if (!process.waitForFinished(std::chrono::seconds(120))) {
        process.kill();
        answer.error = tr("The share helper did not finish in time.");
        return answer;
    }
    answer.output = process.standardOutput();
    answer.error = process.standardError();
    return answer;
}

std::string currentUserName()
{
    if (const passwd* user = ::getpwuid(::getuid()))
        return user->pw_name;
    return {};
}

// pkexec asks for the password of whoever runs the file manager, and the helper
// runs under that user's name.
Answer runPrivileged(const std::string& action, const std::string& userName, const std::string& input)
{
    Answer answer;
    bayu::base::EventLoop loop;
    bayu::base::Process process(&loop);
    process.onFinished = [&answer](int code, bool signal) { answer.exitCode = signal ? -1 : code; };
    if (!process.start("pkexec", {kHelper, action, "--user", userName})) {
        answer.error = tr("pkexec is not installed.");
        return answer;
    }
    if (!input.empty()) {
        process.setStandardInputOpen(true);
        process.writeStandardInput(input + "\n");
        process.closeStandardInput();
    }
    if (!process.waitForFinished(std::chrono::seconds(600))) {
        process.kill();
        answer.error = tr("Authentication was not answered in time.");
        return answer;
    }
    answer.output = process.standardOutput();
    answer.error = process.standardError();
    // 126 is pkexec's "dismissed", 127 its "not authorized".
    if (answer.exitCode == 126 || answer.exitCode == 127) {
        answer.error = tr("Authentication was cancelled or refused.");
    }
    return answer;
}

} // namespace

std::string localAddress()
{
    struct ifaddrs* list = nullptr;
    if (::getifaddrs(&list) != 0)
        return {};
    std::string fallback;
    for (struct ifaddrs* it = list; it; it = it->ifa_next) {
        if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET)
            continue;
        if (!(it->ifa_flags & IFF_UP) || (it->ifa_flags & IFF_LOOPBACK))
            continue;
        char text[INET_ADDRSTRLEN] = {};
        const auto* address = reinterpret_cast<const struct sockaddr_in*>(it->ifa_addr);
        if (!::inet_ntop(AF_INET, &address->sin_addr, text, sizeof(text)))
            continue;
        if (fallback.empty())
            fallback = text;
        // 169.254.x.x is what an interface has before DHCP answers.
        if (!std::string(text).starts_with("169.254."))
            break;
    }
    ::freeifaddrs(list);
    return fallback;
}

void statusAsync(std::function<void(Status)> done)
{
    bayu::base::runInThread(
            [] {
                const Answer answer = runHelper({"status"});
                Status status;
                status.address = localAddress();
                status.known = answer.exitCode == 0;
                status.active = status.known && answer.output.find("active 1") != std::string::npos;
                return status;
            },
            std::move(done))
            .detach();
}

void enableAsync(std::function<void(bool, const std::string&)> done)
{
    bayu::base::runInThread(
            [] {
                const Answer answer = runPrivileged("enable", currentUserName(), {});
                const bool ok = answer.exitCode == 0;
                return std::make_pair(ok, ok ? std::string() : errorFrom(answer));
            },
            [done = std::move(done)](std::pair<bool, std::string> result) { done(result.first, result.second); })
            .detach();
}

void disableAsync(std::function<void(bool, const std::string&)> done)
{
    bayu::base::runInThread(
            [] {
                const Answer answer = runPrivileged("disable", currentUserName(), {});
                const bool ok = answer.exitCode == 0;
                return std::make_pair(ok, ok ? std::string() : errorFrom(answer));
            },
            [done = std::move(done)](std::pair<bool, std::string> result) { done(result.first, result.second); })
            .detach();
}

void setPasswordAsync(const std::string& password, std::function<void(bool, const std::string&)> done)
{
    bayu::base::runInThread(
            [password] {
                const Answer answer = runPrivileged("password", currentUserName(), password);
                const bool ok = answer.exitCode == 0;
                return std::make_pair(ok, ok ? std::string() : errorFrom(answer));
            },
            [done = std::move(done)](std::pair<bool, std::string> result) { done(result.first, result.second); })
            .detach();
}

} // namespace fm::sharing
