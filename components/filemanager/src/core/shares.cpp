// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/shares.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/process.h"
#include "base/strings.h"
#include "base/thread_pool.h"

#include <algorithm>
#include <chrono>

using bayu::i18n::tr;

namespace fm::shares {

// One folder's share, as `net usershare info --long` prints it:
//
//   [Public]
//   path=/home/me/Public
//   comment=Share
//   usershare_acl=Everyone:R,
//   guest_ok=n
static Share parseShare(const std::vector<std::string>& lines)
{
    Share share;
    for (const std::string& line : lines) {
        const std::string_view text = bayu::base::strings::trimmed(line);
        if (text.empty())
            continue;
        if (text.front() == '[' && text.back() == ']') {
            share.name = std::string(text.substr(1, text.size() - 2));
            continue;
        }
        const size_t equals = text.find('=');
        if (equals == std::string::npos)
            continue;
        const std::string key{text.substr(0, equals)};
        const std::string value{bayu::base::strings::trimmed(text.substr(equals + 1))};
        if (key == "path")
            share.path = value;
        else if (key == "comment")
            share.comment = value;
        else if (key == "guest_ok")
            share.guest = value == "y" || value == "yes";
        else if (key == "usershare_acl")
            // Listed as Everyone:F, Everyone:R, ...: any full-control grant
            // is a writable share.
            share.writable = value.find("Everyone:F") != std::string::npos
                    || value.find("everyone:F") != std::string::npos;
    }
    return share;
}

std::vector<Share> parseUsershareInfo(const std::string& output)
{
    std::vector<Share> shares;
    std::vector<std::string> block;
    for (const std::string& line : bayu::base::strings::split(output, '\n')) {
        const std::string_view text = bayu::base::strings::trimmed(line);
        if (text.empty()) {
            continue;
        }
        if (text.front() == '[' && !block.empty()) {
            shares.push_back(parseShare(block));
            block.clear();
        }
        block.push_back(line);
    }
    if (!block.empty())
        shares.push_back(parseShare(block));
    return shares;
}

std::string shareNameForPath(const std::vector<Share>& shares, const std::string& path)
{
    if (path.empty())
        return {};
    const std::string wanted = bayu::base::strings::endsWith(path, "/") ? path.substr(0, path.size() - 1) : path;
    for (const Share& share : shares) {
        const std::string shared = bayu::base::strings::endsWith(share.path, "/")
                ? share.path.substr(0, share.path.size() - 1)
                : share.path;
        if (shared == wanted)
            return share.name;
    }
    return {};
}

std::string sanitizeShareName(const std::string& text)
{
    std::string name;
    for (const char c : text) {
        const bool allowed = bayu::base::strings::isAsciiAlpha(c) || bayu::base::strings::isAsciiDigit(c) || c == ' ' || c == '-'
                || c == '_' || c == '.';
        const char out = allowed ? c : ' ';
        if (out == ' ' && (name.empty() || name.back() == ' '))
            continue;
        name.push_back(out);
    }
    while (!name.empty() && name.back() == ' ')
        name.pop_back();
    return name;
}

bool validShareName(const std::string& name, std::string* why)
{
    const auto fail = [why](const std::string& text) {
        if (why)
            *why = text;
        return false;
    };
    if (name.empty())
        return fail(tr("The share needs a name."));
    if (name.size() > 64)
        return fail(tr("A share name is at most 64 characters long."));
    for (const char c : name) {
        const bool allowed = bayu::base::strings::isAsciiAlpha(c) || bayu::base::strings::isAsciiDigit(c) || c == ' ' || c == '-'
                || c == '_' || c == '.';
        if (!allowed)
            return fail(tr("A share name takes letters, digits, spaces, dashes, underscores and dots only."));
    }
    if (name.front() == ' ' || name.back() == ' ')
        return fail(tr("A share name cannot start or end with a space."));
    return true;
}

std::string defaultShareName(const std::string& path, const std::vector<Share>& shares)
{
    const std::string_view leaf = path.empty() ? std::string_view() : bayu::base::strings::section(path, '/', -1);
    std::string base = sanitizeShareName(leaf.empty() ? std::string(tr("Share")) : std::string(leaf));
    const auto taken = [&shares](const std::string& name) {
        return std::any_of(shares.begin(), shares.end(),
                           [&name](const Share& share) {
                               return bayu::base::strings::equalsIgnoreAsciiCase(share.name, name);
                           });
    };
    if (!taken(base))
        return base;
    for (int suffix = 2; suffix < 1000; ++suffix) {
        const std::string candidate = base + " (" + std::to_string(suffix) + ")";
        if (!taken(candidate))
            return candidate;
    }
    return base;
}

bool Client::run(const std::vector<std::string>& arguments, std::string* output, std::string* error) const
{
    // The work runs on a pool thread, which has no loop of its own.
    bayu::base::EventLoop loop;
    bayu::base::Process process(&loop);
    if (!process.start("net", arguments)) {
        if (error)
            *error = tr("Samba is not installed. Install samba-common-tools to share folders.");
        return false;
    }
    int exitCode = -1;
    bool crashed = false;
    process.onFinished = [&exitCode, &crashed](int code, bool signal) {
        exitCode = code;
        crashed = signal;
    };
    if (!process.waitForFinished(std::chrono::seconds(20))) {
        process.kill();
        if (error)
            *error = tr("Samba took too long to answer.");
        return false;
    }
    if (output)
        *output = process.standardOutput();
    const std::string errors{bayu::base::strings::trimmed(process.standardError())};
    if (error)
        *error = errors;
    if (crashed || exitCode != 0) {
        if (error && errors.empty())
            *error = tr("Samba could not change the share.");
        return false;
    }
    return true;
}

std::vector<Share> Client::list() const
{
    std::string output;
    std::string error;
    std::vector<Share> shares;
    // A machine that shares nothing, or has no Samba, lists nothing.
    if (!run({"usershare", "info", "--long"}, &output, &error))
        return shares;
    return parseUsershareInfo(output);
}

bool Client::create(const std::string& name, const std::string& path, const std::string& comment, bool writable,
                    bool guest, std::string* error) const
{
    // net usershare add <name> <path> [comment] [acl] [guest_ok=[y|n]]
    const std::string acl = writable ? "Everyone:F" : "Everyone:R";
    const std::string guests = guest ? "guest_ok=y" : "guest_ok=n";
    return run({"usershare", "add", name, path, comment, acl, guests}, nullptr, error);
}

bool Client::remove(const std::string& name, std::string* error) const
{
    return run({"usershare", "delete", name}, nullptr, error);
}

bool Client::available() const
{
    // `net usershare info` answers even with no shares, and fails without
    // Samba at all.
    std::string output;
    return run({"usershare", "info"}, &output, nullptr);
}

void listAsync(std::function<void(std::vector<Share> shares, bool available)> done)
{
    // The caller has no job of its own to keep: the result is delivered to
    // whoever asked, and the callback checks whether that is still there.
    bayu::base::runInThread(
            [] {
                const Client client;
                return std::make_pair(client.list(), client.available());
            },
            [done = std::move(done)](std::pair<std::vector<Share>, bool> result) {
                done(std::move(result.first), result.second);
            })
            .detach();
}

void saveAsync(const Share& share, bool wanted, std::function<void(bool, const std::string&)> done)
{
    bayu::base::runInThread(
            [share, wanted] {
                const Client client;
                std::string error;
                const bool ok = wanted ? client.create(share.name, share.path, share.comment, share.writable, share.guest, &error)
                                       : client.remove(share.name, &error);
                return std::make_pair(ok, error);
            },
            [done = std::move(done)](std::pair<bool, std::string> result) { done(result.first, result.second); })
            .detach();
}

} // namespace fm::shares
