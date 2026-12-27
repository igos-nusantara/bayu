// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "auth_helper_policy.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pwd.h>
#include <security/pam_appl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

namespace {
struct Credential {
    std::array<char, 4097> bytes {};
    bool answered = false;

    ~Credential() { explicit_bzero(bytes.data(), bytes.size()); }
};

int conversation(int count, const pam_message **messages, pam_response **responses, void *data)
{
    if (count <= 0 || count > 32 || !messages || !responses)
        return PAM_CONV_ERR;
    auto &credential = *static_cast<Credential *>(data);
    auto *reply = static_cast<pam_response *>(calloc(count, sizeof(pam_response)));
    if (!reply)
        return PAM_BUF_ERR;
    for (int i = 0; i < count; ++i) {
        if (messages[i]->msg_style == PAM_PROMPT_ECHO_OFF && !credential.answered) {
            credential.answered = true;
            reply[i].resp = strdup(credential.bytes.data());
            if (reply[i].resp)
                continue;
        } else if (messages[i]->msg_style == PAM_TEXT_INFO
                   || messages[i]->msg_style == PAM_ERROR_MSG) {
            continue;
        }
        // Named, never echoed: what PAM asked that this one-password helper
        // cannot answer is the first thing to look for when an unlock fails.
        fprintf(stderr, "bayu-auth-helper: unanswered PAM message (style %d)\n",
                messages[i]->msg_style);
        for (int j = 0; j < count; ++j) {
            if (reply[j].resp) {
                explicit_bzero(reply[j].resp, strlen(reply[j].resp));
                free(reply[j].resp);
            }
        }
        free(reply);
        return PAM_CONV_ERR;
    }
    *responses = reply;
    return PAM_SUCCESS;
}
} // namespace

int main()
{
    const rlimit limit {0, 0};
    setrlimit(RLIMIT_CORE, &limit);
    prctl(PR_SET_DUMPABLE, 0);
    alarm(35);
    const passwd *user = getpwuid(getuid());
    if (!user)
        return 1;
    Credential credential;
    size_t size = 0;
    for (;;) {
        const ssize_t n =
                read(STDIN_FILENO, credential.bytes.data() + size, credential.bytes.size() - size);
        if (n < 0)
            return 1;
        if (!n)
            break;
        size += size_t(n);
        if (size >= credential.bytes.size())
            return 1;
    }
    if (!size || memchr(credential.bytes.data(), 0, size))
        return 1;
    pam_conv conv {conversation, &credential};
    pam_handle_t *handle = nullptr;
    const char *step = "pam_start";
    int result = pam_start("bayu-auth", user->pw_name, &conv, &handle);
    if (result == PAM_SUCCESS) {
        step = "pam_authenticate";
        result = pam_authenticate(handle, bayu::auth::helper::kAuthenticateFlags);
        int account = PAM_SUCCESS;
        if (result == PAM_SUCCESS) {
            step = "pam_acct_mgmt";
            account = pam_acct_mgmt(handle, 0);
            if (account == PAM_NEW_AUTHTOK_REQD)
                fprintf(stderr, "bayu-auth-helper: password of %s is due for a change\n",
                        user->pw_name);
        }
        result = bayu::auth::helper::unlockResult(result, account);
    }
    // The lock screen only says "failed"; the session's log says why, so a
    // rejected right password (issue #139) can be told from a wrong one.
    if (result != PAM_SUCCESS)
        fprintf(stderr, "bayu-auth-helper: %s for %s: %s\n", step, user->pw_name,
                pam_strerror(handle, result));
    else if (!credential.answered)
        fprintf(stderr, "bayu-auth-helper: %s has no password; PAM let it in unasked\n",
                user->pw_name);
    if (handle)
        pam_end(handle, result);
    return result == PAM_SUCCESS ? 0 : 1;
}
