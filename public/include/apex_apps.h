#ifndef APEX_APPS_H
#define APEX_APPS_H

#include "apex_types.h"

/* Phase 14C: Control Panel / Settings, File Explorer & Core Productivity Suite */
void AppRunSettingsControlPanel(void);
void AppRunSettingsTab(int initial_tab);
void AppRunFileExplorer(void);
void AppRunNotepad(PCSTR initial_title, PCSTR initial_text);
void AppRunCalculator(void);
void AppRunRegedit(void);
void AppRunPaint(void);

/* Phase 14D: Web Browser & Media Player */
void AppRunWebBrowser(void);
void AppRunMediaPlayer(void);

/* Phase 14E: Classic Desktop Games Suite */
void AppRunGamesHub(void);

/* Phase 16: Preinstalled FOSS Suite Hub & System Utilities */
void AppRunSystemMonitor(void);
void AppRunArchiveInspector(void);
void AppRunDocumentReader(void);
void AppRunFossSuiteHub(void);

/* Milestone 30.1 (v0.4.1): CMOS RTC Clock & Ctrl+Alt+Del Security Dialog */
typedef struct _APEX_RTC_TIME {
    USHORT  Year;
    UCHAR   Month;
    UCHAR   Day;
    UCHAR   Weekday; /* 0=Sun .. 6=Sat */
    UCHAR   Hour;
    UCHAR   Minute;
    UCHAR   Second;
    BOOLEAN Valid;
} APEX_RTC_TIME;

void HalReadRtcTime(APEX_RTC_TIME *out);
void AppRunClockApp(void);
int  AppRunSecurityDialog(void);

#endif /* APEX_APPS_H */
