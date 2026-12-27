// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#pragma once

#include <security/pam_appl.h>

// What bayu-auth-helper asks PAM and which answers unlock the screen. Kept
// apart from the helper's main() so tests can check it without PAM running.
namespace bayu::auth::helper {

// Flags for pam_authenticate: the same as bayu-dm's helper (0). With
// PAM_DISALLOW_NULL_AUTHTOK, pam_unix refuses every password of an account
// whose shadow entry is empty, which the live ISO's user has, while bayu-dm
// lets that account in with anything typed (issue #139). Whether an empty
// password is allowed is the PAM stack's decision (nullok), not the helper's.
inline constexpr int kAuthenticateFlags = 0;

// The PAM result that decides the unlock, given pam_authenticate's result
// and, once it succeeded, pam_acct_mgmt's. PAM_SUCCESS unlocks, even when
// PAM never asked for the password (an account without one).
inline int unlockResult(int authenticate, int account)
{
    if (authenticate != PAM_SUCCESS)
        return authenticate;
    // A password due for a change is still the right password, and bayu-dm
    // lets it in (pam_chauthtok). The lock screen has nowhere to change it,
    // so refusing it would shut the user out of their own running session.
    // An expired or locked account (PAM_ACCT_EXPIRED, PAM_PERM_DENIED,
    // PAM_AUTH_ERR) still fails.
    if (account == PAM_NEW_AUTHTOK_REQD)
        return PAM_SUCCESS;
    return account;
}

} // namespace bayu::auth::helper
