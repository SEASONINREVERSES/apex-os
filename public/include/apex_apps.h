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

#endif /* APEX_APPS_H */
