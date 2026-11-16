/**************************************************************************
 *
 * Copyright (C) 2026 Sascha Kiefer
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 **************************************************************************/

/*
 * Multisample format probing on hosts with ARB_texture_storage but without
 * ARB_texture_storage_multisample, such as Apple's OpenGL 4.1.
 */
#include <check.h>
#include <stdlib.h>
#include <epoxy/egl.h>
#include <epoxy/gl.h>

#include "vrend/vrend_renderer.h"

static EGLDisplay dpy;
static EGLContext ctx;

static void make_gl_current(void)
{
   static const EGLint attribs[] = {
      EGL_CONTEXT_MAJOR_VERSION, 3,
      EGL_CONTEXT_MINOR_VERSION, 2,
      EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
      EGL_NONE
   };

   dpy = eglGetPlatformDisplayEXT(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
   ck_assert_ptr_ne(dpy, EGL_NO_DISPLAY);
   ck_assert(eglInitialize(dpy, NULL, NULL));
   ck_assert(eglBindAPI(EGL_OPENGL_API));
   ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attribs);
   ck_assert_ptr_ne(ctx, EGL_NO_CONTEXT);
   ck_assert(eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx));
}

static void release_gl(void)
{
   eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
   eglDestroyContext(dpy, ctx);
   eglTerminate(dpy);
}

START_TEST(storage_format_multisample_without_storage_multisample)
{
   struct vrend_format_table *table =
      calloc(VIRGL_FORMAT_MAX_EXTENDED, sizeof(*table));
   ck_assert_ptr_nonnull(table);

   make_gl_current();

   table[VIRGL_FORMAT_R8G8B8A8_UNORM].internalformat = GL_RGBA8;
   table[VIRGL_FORMAT_R8G8B8A8_UNORM].flags = VIRGL_TEXTURE_CAN_TEXTURE_STORAGE;

   /* Storage multisample unavailable: probing must fall back to glTexImage2DMultisample. */
   vrend_check_texture_multisample(table, false);
   ck_assert(table[VIRGL_FORMAT_R8G8B8A8_UNORM].flags & VIRGL_TEXTURE_CAN_MULTISAMPLE);

   release_gl();
   free(table);
}
END_TEST

static Suite *virgl_multisample_suite(void)
{
   Suite *s = suite_create("virgl_multisample");
   TCase *tc_core = tcase_create("multisample");

   tcase_add_test(tc_core, storage_format_multisample_without_storage_multisample);
   suite_add_tcase(s, tc_core);
   return s;
}

int main(void)
{
   Suite *s = virgl_multisample_suite();
   SRunner *sr = srunner_create(s);
   int number_failed;

   srunner_run_all(sr, CK_NORMAL);
   number_failed = srunner_ntests_failed(sr);
   srunner_free(sr);

   return number_failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
