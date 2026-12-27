// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "auth/auth_helper_policy.h"

#include <gtest/gtest.h>

namespace bayu::auth::helper {
namespace {

// Issue #139: the live ISO's user has an empty shadow entry. bayu-dm calls
// pam_authenticate with no flags, so pam_unix (nullok) lets it in with
// anything typed; the lock screen passed PAM_DISALLOW_NULL_AUTHTOK and so
// refused every password, the right one included.
TEST(AuthHelperPolicyTest, AuthenticatesLikeBayuDm)
{
    EXPECT_EQ(kAuthenticateFlags, 0);
    EXPECT_EQ(kAuthenticateFlags & PAM_DISALLOW_NULL_AUTHTOK, 0);
}

// For such an account PAM succeeds without ever asking for the password:
// that success unlocks.
TEST(AuthHelperPolicyTest, SuccessUnlocksEvenWhenPamNeverAsked)
{
    EXPECT_EQ(unlockResult(PAM_SUCCESS, PAM_SUCCESS), PAM_SUCCESS);
}

TEST(AuthHelperPolicyTest, WrongPasswordFails)
{
    EXPECT_EQ(unlockResult(PAM_AUTH_ERR, PAM_SUCCESS), PAM_AUTH_ERR);
    EXPECT_EQ(unlockResult(PAM_MAXTRIES, PAM_SUCCESS), PAM_MAXTRIES);
}

TEST(AuthHelperPolicyTest, PasswordDueForChangeStillUnlocks)
{
    EXPECT_EQ(unlockResult(PAM_SUCCESS, PAM_NEW_AUTHTOK_REQD), PAM_SUCCESS);
}

TEST(AuthHelperPolicyTest, ExpiredOrLockedAccountFails)
{
    EXPECT_EQ(unlockResult(PAM_SUCCESS, PAM_ACCT_EXPIRED), PAM_ACCT_EXPIRED);
    EXPECT_EQ(unlockResult(PAM_SUCCESS, PAM_PERM_DENIED), PAM_PERM_DENIED);
    EXPECT_EQ(unlockResult(PAM_SUCCESS, PAM_AUTH_ERR), PAM_AUTH_ERR);
}

} // namespace
} // namespace bayu::auth::helper
