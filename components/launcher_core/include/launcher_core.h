#pragma once

// Portable launcher core: no board or display code here.
// Later phases add: partition scan by project_name, boot-policy byte read/write, select + reset.

#ifdef __cplusplus
extern "C" {
#endif

// Log which partition and image (project_name, version) is running.
void launcher_core_log_running(void);

#ifdef __cplusplus
}
#endif
