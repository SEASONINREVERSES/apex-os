#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ob.h"
#include "apex_se.h"

SID SeWorldSid;       /* S-1-1-0 */
SID SeLocalSystemSid; /* S-1-5-18 */
SID SeLocalAdminsSid; /* S-1-5-32-544 */

static ACCESS_TOKEN g_SystemToken;

static void init_sid(PSID sid, UCHAR authority_low, UCHAR sub_count, ULONG sub0, ULONG sub1) {
    uint8_t *raw = (uint8_t *)sid;
    for (SIZE_T i = 0; i < sizeof(SID); ++i) raw[i] = 0;
    sid->Revision               = SID_REVISION;
    sid->SubAuthorityCount      = sub_count;
    sid->IdentifierAuthority[5] = authority_low;
    if (sub_count >= 1) sid->SubAuthority[0] = sub0;
    if (sub_count >= 2) sid->SubAuthority[1] = sub1;
}

BOOLEAN SeEqualSid(const SID *a, const SID *b) {
    if (!a || !b) return FALSE;
    if (a->Revision != b->Revision || a->SubAuthorityCount != b->SubAuthorityCount) {
        return FALSE;
    }
    for (int i = 0; i < 6; ++i) {
        if (a->IdentifierAuthority[i] != b->IdentifierAuthority[i]) return FALSE;
    }
    for (UCHAR i = 0; i < a->SubAuthorityCount && i < SID_MAX_SUB_AUTHORITIES; ++i) {
        if (a->SubAuthority[i] != b->SubAuthority[i]) return FALSE;
    }
    return TRUE;
}

static BOOLEAN token_has_privilege(const ACCESS_TOKEN *token, ULONG priv_luid) {
    for (ULONG i = 0; i < token->PrivilegeCount && i < TOKEN_MAX_PRIVILEGES; ++i) {
        if (token->Privileges[i].Luid == priv_luid && token->Privileges[i].Enabled) {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOLEAN token_matches_sid(const ACCESS_TOKEN *token, const SID *sid, BOOLEAN for_deny) {
    if (SeEqualSid(&token->User, sid)) {
        return TRUE;
    }
    for (ULONG i = 0; i < token->GroupCount && i < TOKEN_MAX_GROUPS; ++i) {
        ULONG attr = token->Groups[i].Attributes;
        if (for_deny) {
            /* Contract Section 17.3: USE_FOR_DENY_ONLY groups trigger Deny ACEs */
            if ((attr & (SE_GROUP_ENABLED | SE_GROUP_USE_FOR_DENY_ONLY)) != 0 &&
                SeEqualSid(&token->Groups[i].Sid, sid)) {
                return TRUE;
            }
        } else {
            /* USE_FOR_DENY_ONLY groups CANNOT grant Allow ACEs */
            if ((attr & SE_GROUP_ENABLED) != 0 &&
                (attr & SE_GROUP_USE_FOR_DENY_ONLY) == 0 &&
                SeEqualSid(&token->Groups[i].Sid, sid)) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

void SeInitializeSecurityMonitor(void) {
    init_sid(&SeWorldSid,       1, 1, 0,  0);   /* S-1-1-0 Everyone */
    init_sid(&SeLocalSystemSid, 5, 1, 18, 0);   /* S-1-5-18 Local System */
    init_sid(&SeLocalAdminsSid, 5, 2, 32, 544); /* S-1-5-32-544 Administrators */

    g_SystemToken.AuthenticationId = 0x3E7ULL; /* SYSTEM_LUID */
    g_SystemToken.User             = SeLocalSystemSid;
    g_SystemToken.GroupCount       = 2;
    g_SystemToken.Groups[0].Sid        = SeLocalAdminsSid;
    g_SystemToken.Groups[0].Attributes = SE_GROUP_ENABLED | SE_GROUP_OWNER;
    g_SystemToken.Groups[1].Sid        = SeWorldSid;
    g_SystemToken.Groups[1].Attributes = SE_GROUP_ENABLED;

    g_SystemToken.PrivilegeCount       = 3;
    g_SystemToken.Privileges[0].Luid    = SE_CREATE_TOKEN_PRIVILEGE;
    g_SystemToken.Privileges[0].Enabled = TRUE;
    g_SystemToken.Privileges[1].Luid    = SE_SECURITY_PRIVILEGE;
    g_SystemToken.Privileges[1].Enabled = TRUE;
    g_SystemToken.Privileges[2].Luid    = SE_DEBUG_PRIVILEGE;
    g_SystemToken.Privileges[2].Enabled = TRUE;
    g_SystemToken.SessionId             = 0;
    g_SystemToken.IsImpersonation       = FALSE;
    g_SystemToken.ImpersonationLevel    = SecurityImpersonation;
}

PACCESS_TOKEN SeGetSystemToken(void) {
    return &g_SystemToken;
}

/* Exact SeAccessCheck Evaluation Order (Contract Section 17.3) */
NTSTATUS SeAccessCheck(const SECURITY_DESCRIPTOR *sd,
                       const ACCESS_TOKEN *token,
                       ACCESS_MASK desired_access,
                       ACCESS_MASK *out_granted_access) {
    if (!sd || !token || !out_granted_access) {
        return STATUS_INVALID_PARAMETER;
    }
    *out_granted_access = 0;

    /* Step 2: Check SeSecurityPrivilege if ACCESS_SYSTEM_SECURITY requested */
    if ((desired_access & ACCESS_SYSTEM_SECURITY) != 0) {
        if (!token_has_privilege(token, SE_SECURITY_PRIVILEGE)) {
            return STATUS_PRIVILEGE_NOT_HELD;
        }
    }

    /* Step 3: NULL DACL grants unrestricted full access to everyone */
    if (sd->Dacl == NULL) {
        *out_granted_access = desired_access;
        return STATUS_SUCCESS;
    }

    ACCESS_MASK remaining = desired_access & ~ACCESS_SYSTEM_SECURITY;
    ACCESS_MASK granted   = desired_access & ACCESS_SYSTEM_SECURITY;

    /* Step 5: Owner implicit rights (READ_CONTROL | WRITE_DAC) */
    if (sd->Owner && token_matches_sid(token, sd->Owner, FALSE)) {
        ACCESS_MASK implicit = remaining & (READ_CONTROL | WRITE_DAC);
        granted   |= implicit;
        remaining &= ~implicit;
        if (remaining == 0) {
            *out_granted_access = granted;
            return STATUS_SUCCESS;
        }
    }

    /* Step 6: Sequential ACE walk from index 0 to N-1 */
    const ACL *dacl = sd->Dacl;
    for (ULONG i = 0; i < dacl->AceCount && i < ACL_MAX_ACES; ++i) {
        const ACE_ENTRY *ace = &dacl->Aces[i];
        if (ace->AceFlags & INHERIT_ONLY_ACE) {
            continue;
        }
        if (ace->AceType == ACCESS_DENIED_ACE_TYPE) {
            if (token_matches_sid(token, &ace->Sid, TRUE) && (ace->Mask & remaining) != 0) {
                return STATUS_ACCESS_DENIED;
            }
        } else if (ace->AceType == ACCESS_ALLOWED_ACE_TYPE) {
            if (token_matches_sid(token, &ace->Sid, FALSE)) {
                ACCESS_MASK newly_granted = remaining & ace->Mask;
                granted   |= newly_granted;
                remaining &= ~newly_granted;
                if (remaining == 0) {
                    *out_granted_access = granted;
                    return STATUS_SUCCESS;
                }
            }
        }
    }

    /* Step 7: Any ungranted bits -> STATUS_ACCESS_DENIED (Empty DACL lands here!) */
    return STATUS_ACCESS_DENIED;
}

void SeRunConformanceTests(void) {
    HalDisplayString("[SE] Running Section 17.3 SeAccessCheck Conformance Suite...\n");

    ACCESS_TOKEN user_tok;
    uint8_t *raw = (uint8_t *)&user_tok;
    for (SIZE_T i = 0; i < sizeof(user_tok); ++i) raw[i] = 0;
    user_tok.User                 = SeWorldSid;
    user_tok.GroupCount           = 1;
    user_tok.Groups[0].Sid        = SeLocalAdminsSid;
    user_tok.Groups[0].Attributes = SE_GROUP_USE_FOR_DENY_ONLY;

    ACCESS_MASK granted = 0;

    /* Test 1: NULL DACL allows all */
    SECURITY_DESCRIPTOR sd_null = { 1, NULL, NULL, NULL, NULL };
    NTSTATUS st1 = SeAccessCheck(&sd_null, &user_tok, FILE_READ_DATA, &granted);

    /* Test 2: Empty DACL denies all */
    ACL empty_acl;
    empty_acl.AclRevision = 2;
    empty_acl.AceCount    = 0;
    SECURITY_DESCRIPTOR sd_empty = { 1, NULL, NULL, &empty_acl, NULL };
    NTSTATUS st2 = SeAccessCheck(&sd_empty, &user_tok, FILE_READ_DATA, &granted);

    /* Test 3: USE_FOR_DENY_ONLY group triggers Deny ACE even when World Allow follows */
    ACL deny_acl;
    deny_acl.AclRevision      = 2;
    deny_acl.AceCount         = 2;
    deny_acl.Aces[0].AceType  = ACCESS_DENIED_ACE_TYPE;
    deny_acl.Aces[0].AceFlags = 0;
    deny_acl.Aces[0].Mask     = FILE_READ_DATA;
    deny_acl.Aces[0].Sid      = SeLocalAdminsSid;
    deny_acl.Aces[1].AceType  = ACCESS_ALLOWED_ACE_TYPE;
    deny_acl.Aces[1].AceFlags = 0;
    deny_acl.Aces[1].Mask     = FILE_READ_DATA;
    deny_acl.Aces[1].Sid      = SeWorldSid;
    SECURITY_DESCRIPTOR sd_deny = { 1, NULL, NULL, &deny_acl, NULL };
    NTSTATUS st3 = SeAccessCheck(&sd_deny, &user_tok, FILE_READ_DATA, &granted);

    /* Test 4: ACCESS_SYSTEM_SECURITY without SeSecurityPrivilege -> STATUS_PRIVILEGE_NOT_HELD */
    NTSTATUS st4 = SeAccessCheck(&sd_null, &user_tok, ACCESS_SYSTEM_SECURITY, &granted);

    HalDisplayString("  [SE] NULL DACL allows all            : ");
    HalDisplayString(st1 == STATUS_SUCCESS ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [SE] Empty DACL denies all           : ");
    HalDisplayString(st2 == STATUS_ACCESS_DENIED ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [SE] Deny-only group precedence      : ");
    HalDisplayString(st3 == STATUS_ACCESS_DENIED ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [SE] SACL privilege gate             : ");
    HalDisplayString(st4 == STATUS_PRIVILEGE_NOT_HELD ? "PASS\n" : "FAIL\n");
}
