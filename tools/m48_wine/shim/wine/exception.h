/*
 * Apex OS M48 — Thin Apex-Wine Exception Macro Shim (MIT License)
 */
#ifndef APEX_WINE_EXCEPTION_H
#define APEX_WINE_EXCEPTION_H

#ifndef __TRY
#define __TRY do {
#endif

#ifndef __EXCEPT_PAGE_FAULT
#define __EXCEPT_PAGE_FAULT } while (0); if (0) {
#endif

#ifndef __EXCEPT_ALL
#define __EXCEPT_ALL } while (0); if (0) {
#endif

#ifndef __ENDTRY
#define __ENDTRY }
#endif

#endif /* APEX_WINE_EXCEPTION_H */
