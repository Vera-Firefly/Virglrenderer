#ifndef VTEST_ANDROID_H
#define VTEST_ANDROID_H

#include <stdint.h>
#include "virglrenderer.h"

#ifdef __ANDROID__
#include <android/native_window.h>
VIRGL_EXPORT unsigned vtest_android_abi_version(void);
VIRGL_EXPORT int vtest_android_start(ANativeWindow *window, const char *socket_path);
VIRGL_EXPORT int vtest_android_present(uint32_t handle);
VIRGL_EXPORT int vtest_android_swap_interval(int interval);
VIRGL_EXPORT void vtest_android_stop(void);
bool vtest_android_active(void);
int vtest_android_wake_fd(void);
bool vtest_android_dispatch(void);
void vtest_android_ready(int status);
void vtest_android_callbacks(struct virgl_renderer_callbacks *callbacks);
#endif

#endif
