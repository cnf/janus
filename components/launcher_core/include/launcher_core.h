#pragma once

// Portable launcher core: no board or display code here.
// Later phases add: partition scan by project_name, boot-policy byte read/write, select + reset.

#ifdef __cplusplus
extern "C" {
#endif

// Log which partition and image (project_name, version) is running.
void launcher_core_log_running(void);

// Test aid: record this boot's reset reason in NVS and print the last few boots, oldest first.
// Lets resets done on battery (no console) be read back on the next boot with USB attached.
void launcher_core_boot_history(void);

#ifdef __cplusplus
}
#endif
