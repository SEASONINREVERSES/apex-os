#ifndef APEX_SE_H
#define APEX_SE_H

#include "apex_types.h"

#define SID_REVISION                1U
#define SID_MAX_SUB_AUTHORITIES     8U
#define TOKEN_MAX_GROUPS            8U
#define TOKEN_MAX_PRIVILEGES        8U
#define ACL_MAX_ACES                16U

/* Group Attributes (Contract Section 17.2) */
#define SE_GROUP_ENABLED            0x00000004U
#define SE_GROUP_OWNER              0x00000008U
#define SE_GROUP_USE_FOR_DENY_ONLY  0x00000010U

/* Privilege LUIDs */
#define SE_CREATE_TOKEN_PRIVILEGE   2U
#define SE_SECURITY_PRIVILEGE       8U
#define SE_DEBUG_PRIVILEGE          20U

/* Access Rights */
#define ACCESS_SYSTEM_SECURITY      0x01000000U
#define MAXIMUM_ALLOWED             0x02000000U
#define FILE_READ_DATA              0x00000001U
#define FILE_WRITE_DATA             0x00000002U
#define FILE_EXECUTE                0x00000020U

/* ACE Types & Flags (Contract Section 17.3) */
#define ACCESS_ALLOWED_ACE_TYPE     0x00U
#define ACCESS_DENIED_ACE_TYPE      0x01U
#define INHERIT_ONLY_ACE            0x08U

/* Binary SID Layout (Contract Section 17.1) */
typedef struct __attribute__((packed)) _SID {
    UCHAR  Revision;
    UCHAR  SubAuthorityCount;
    UCHAR  IdentifierAuthority[6]; /* Big-Endian 48-bit authority */
    ULONG  SubAuthority[SID_MAX_SUB_AUTHORITIES];
} SID, *PSID;

typedef struct _SID_AND_ATTRIBUTES {
    SID   Sid;
    ULONG Attributes;
} SID_AND_ATTRIBUTES;

typedef struct _LUID_AND_ATTRIBUTES {
    ULONG   Luid;
    BOOLEAN Enabled;
} LUID_AND_ATTRIBUTES;

typedef enum _SECURITY_IMPERSONATION_LEVEL {
    SecurityAnonymous      = 0,
    SecurityIdentification = 1,
    SecurityImpersonation  = 2,
    SecurityDelegation     = 3
} SECURITY_IMPERSONATION_LEVEL;

typedef struct _ACCESS_TOKEN {
    ULONGLONG                    AuthenticationId;
    SID                          User;
    ULONG                        GroupCount;
    SID_AND_ATTRIBUTES           Groups[TOKEN_MAX_GROUPS];
    ULONG                        PrivilegeCount;
    LUID_AND_ATTRIBUTES          Privileges[TOKEN_MAX_PRIVILEGES];
    ULONG                        SessionId;
    BOOLEAN                      IsImpersonation;
    SECURITY_IMPERSONATION_LEVEL ImpersonationLevel;
} ACCESS_TOKEN, *PACCESS_TOKEN;

typedef struct _ACE_ENTRY {
    UCHAR       AceType;
    UCHAR       AceFlags;
    ACCESS_MASK Mask;
    SID         Sid;
} ACE_ENTRY, *PACE_ENTRY;

typedef struct _ACL {
    UCHAR     AclRevision;
    ULONG     AceCount;
    ACE_ENTRY Aces[ACL_MAX_ACES];
} ACL, *PACL;

typedef struct _SECURITY_DESCRIPTOR {
    UCHAR Revision;
    PSID  Owner;
    PSID  Group;
    PACL  Dacl; /* NULL = allow all; Empty (AceCount==0) = deny all */
    PACL  Sacl;
} SECURITY_DESCRIPTOR, *PSECURITY_DESCRIPTOR;

/* Well-known SIDs */
extern SID SeWorldSid;          /* S-1-1-0 (Everyone) */
extern SID SeLocalSystemSid;    /* S-1-5-18 (Local System) */
extern SID SeLocalAdminsSid;    /* S-1-5-32-544 (Local Administrators) */

void          SeInitializeSecurityMonitor(void);
BOOLEAN       SeEqualSid(const SID *a, const SID *b);
PACCESS_TOKEN SeGetSystemToken(void);
NTSTATUS      SeAccessCheck(const SECURITY_DESCRIPTOR *sd,
                            const ACCESS_TOKEN *token,
                            ACCESS_MASK desired_access,
                            ACCESS_MASK *out_granted_access);
void          SeRunConformanceTests(void);

#endif /* APEX_SE_H */
