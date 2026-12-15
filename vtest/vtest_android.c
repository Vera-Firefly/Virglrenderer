#include "vtest_android.h"

#include <epoxy/gl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "vtest_server.h"
#include "virgl_hw.h"

struct android_context {
   EGLContext context;
   EGLSurface surface;
};

static struct {
   pthread_mutex_t mutex;
   pthread_cond_t cond;
   pthread_t thread;
   atomic_bool running;
   bool ready, stopping, started;
   int status, wake[2], command, interval, result;
   uint32_t handle;
   unsigned sequence, completed;
   ANativeWindow *window;
   char *socket_path;
   EGLDisplay display;
   EGLConfig config;
   EGLContext root;
   EGLSurface surface;
   GLuint framebuffer;
} android = {
   .mutex = PTHREAD_MUTEX_INITIALIZER,
   .cond = PTHREAD_COND_INITIALIZER,
   .wake = {-1, -1},
};

unsigned vtest_android_abi_version(void) { return 1; }
bool vtest_android_active(void) { return android.running; }
int vtest_android_wake_fd(void) { return android.wake[0]; }

void vtest_android_ready(int status)
{
   pthread_mutex_lock(&android.mutex);
   android.status = status;
   android.ready = true;
   pthread_cond_broadcast(&android.cond);
   pthread_mutex_unlock(&android.mutex);
}

static virgl_renderer_gl_context
create_context(void *cookie, int scanout, struct virgl_renderer_gl_ctx_param *params)
{
   (void)cookie;
   (void)scanout;
   struct android_context *ctx = calloc(1, sizeof(*ctx));
   if (!ctx)
      return NULL;
   const EGLint attrs[] = {EGL_CONTEXT_MAJOR_VERSION_KHR, params->major_ver,
                          EGL_CONTEXT_MINOR_VERSION_KHR, params->minor_ver, EGL_NONE};
   const EGLint surface_attrs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
   eglBindAPI(EGL_OPENGL_ES_API);
   ctx->context = eglCreateContext(android.display, android.config,
                                  android.root, attrs);
   ctx->surface = eglCreatePbufferSurface(android.display, android.config, surface_attrs);
   if (ctx->context == EGL_NO_CONTEXT || ctx->surface == EGL_NO_SURFACE) {
      if (ctx->context != EGL_NO_CONTEXT)
         eglDestroyContext(android.display, ctx->context);
      if (ctx->surface != EGL_NO_SURFACE)
         eglDestroySurface(android.display, ctx->surface);
      free(ctx);
      return NULL;
   }
   return ctx;
}

static void destroy_context(void *cookie, virgl_renderer_gl_context context)
{
   (void)cookie;
   struct android_context *ctx = context;
   if (!ctx)
      return;
   eglDestroyContext(android.display, ctx->context);
   eglDestroySurface(android.display, ctx->surface);
   free(ctx);
}

static int make_current(void *cookie, int scanout, virgl_renderer_gl_context context)
{
   (void)cookie;
   (void)scanout;
   struct android_context *ctx = context;
   EGLSurface surface = ctx ? ctx->surface : EGL_NO_SURFACE;
   return eglMakeCurrent(android.display, surface, surface,
                         ctx ? ctx->context : EGL_NO_CONTEXT) ? 0 : -EIO;
}

void vtest_android_callbacks(struct virgl_renderer_callbacks *callbacks)
{
   callbacks->create_gl_context = create_context;
   callbacks->destroy_gl_context = destroy_context;
   callbacks->make_current = make_current;
}

static int present(uint32_t handle)
{
   struct virgl_renderer_resource_info info;
   if (!handle || virgl_renderer_resource_get_info(handle, &info))
      return -EAGAIN;
   virgl_renderer_force_ctx_0();
   EGLContext context = eglGetCurrentContext();
   EGLSurface old_surface = eglGetCurrentSurface(EGL_DRAW);
   glFinish();
   if (!eglMakeCurrent(android.display, android.surface, android.surface, android.root))
      return -EIO;
   GLint read_fb, draw_fb;
   glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
   glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fb);
   GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
   if (!android.framebuffer)
      glGenFramebuffers(1, &android.framebuffer);
   glBindFramebuffer(GL_READ_FRAMEBUFFER, android.framebuffer);
   glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                          GL_TEXTURE_2D, info.tex_id, 0);
   int ret = -EIO;
   if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
      EGLint width, height;
      eglQuerySurface(android.display, android.surface, EGL_WIDTH, &width);
      eglQuerySurface(android.display, android.surface, EGL_HEIGHT, &height);
      glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
      glDisable(GL_SCISSOR_TEST);
      glBlitFramebuffer(0, info.height, info.width, 0, 0, 0, width, height,
                         GL_COLOR_BUFFER_BIT, GL_NEAREST);
      ret = eglSwapBuffers(android.display, android.surface) ? 0 : -EIO;
   }
   glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
   glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fb);
   glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw_fb);
   if (scissor)
      glEnable(GL_SCISSOR_TEST);
   if (!eglMakeCurrent(android.display, old_surface, old_surface, context))
      ret = -EIO;
   return ret;
}

bool vtest_android_dispatch(void)
{
   char data[32];
   while (recv(android.wake[0], data, sizeof(data), MSG_DONTWAIT) > 0) {}
   pthread_mutex_lock(&android.mutex);
   int command = android.command;
   unsigned sequence = android.sequence;
   int interval = android.interval;
   uint32_t handle = android.handle;
   bool stop = android.stopping;
   pthread_mutex_unlock(&android.mutex);
   if (!command)
      return !stop;
   int ret = 0;
   if (command == 1)
      ret = present(handle);
   else if (command == 2) {
      EGLContext context = eglGetCurrentContext();
      EGLSurface draw = eglGetCurrentSurface(EGL_DRAW);
      EGLSurface read = eglGetCurrentSurface(EGL_READ);
      ret = eglMakeCurrent(android.display, android.surface, android.surface, android.root) &&
            eglSwapInterval(android.display, interval) ? 0 : -EIO;
      if (!eglMakeCurrent(android.display, draw, read, context))
         ret = -EIO;
   }
   pthread_mutex_lock(&android.mutex);
   android.result = ret;
   android.completed = sequence;
   android.command = 0;
   pthread_cond_broadcast(&android.cond);
   pthread_mutex_unlock(&android.mutex);
   return !stop;
}

static void *server_thread(void *unused)
{
   (void)unused;
   pthread_setname_np(pthread_self(), "virgl-vtest");
   android.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
   EGLint count;
   const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
                          EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
                          EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                          EGL_ALPHA_SIZE, 8, EGL_NONE};
   int status = -EIO;
   if (!eglInitialize(android.display, NULL, NULL) ||
       !eglChooseConfig(android.display, attrs, &android.config, 1, &count) || !count)
      goto done;
   EGLint visual;
   eglGetConfigAttrib(android.display, android.config, EGL_NATIVE_VISUAL_ID, &visual);
   ANativeWindow_setBuffersGeometry(android.window, 0, 0, visual);
   android.surface = eglCreateWindowSurface(android.display, android.config, android.window, NULL);
   const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
   eglBindAPI(EGL_OPENGL_ES_API);
   android.root = eglCreateContext(android.display, android.config, EGL_NO_CONTEXT, ctx_attrs);
   if (!android.surface || !android.root ||
       !eglMakeCurrent(android.display, android.surface, android.surface, android.root))
      goto done;
   char *argv[] = {"virgl-vtest", "--no-loop-or-fork", "--use-gles",
                   "--socket-path", android.socket_path, NULL};
   status = vtest_main(5, argv);
done:
   if (android.framebuffer && android.root && android.surface &&
       eglMakeCurrent(android.display, android.surface, android.surface, android.root))
      glDeleteFramebuffers(1, &android.framebuffer);
   android.framebuffer = 0;
   eglMakeCurrent(android.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
   if (android.root)
      eglDestroyContext(android.display, android.root);
   if (android.surface)
      eglDestroySurface(android.display, android.surface);
   if (android.display)
      eglTerminate(android.display);
   pthread_mutex_lock(&android.mutex);
   android.running = false;
   android.status = status;
   android.ready = true;
   pthread_cond_broadcast(&android.cond);
   pthread_mutex_unlock(&android.mutex);
   return NULL;
}

int vtest_android_start(ANativeWindow *window, const char *socket_path)
{
   if (!window || !socket_path || strlen(socket_path) >= 108)
      return -EINVAL;
   pthread_mutex_lock(&android.mutex);
   if (android.started) {
      pthread_mutex_unlock(&android.mutex);
      return -EBUSY;
   }
   android.socket_path = strdup(socket_path);
   if (!android.socket_path || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, android.wake)) {
      free(android.socket_path);
      pthread_mutex_unlock(&android.mutex);
      return -ENOMEM;
   }
   ANativeWindow_acquire(window);
   android.window = window;
   android.ready = android.stopping = false;
   android.running = true;
   android.status = 0;
   android.sequence = android.completed = 0;
   android.display = EGL_NO_DISPLAY;
   android.root = EGL_NO_CONTEXT;
   android.surface = EGL_NO_SURFACE;
   android.command = 0;
   android.framebuffer = 0;
   int ret = pthread_create(&android.thread, NULL, server_thread, NULL);
   if (ret) {
      android.running = false;
      close(android.wake[0]);
      close(android.wake[1]);
      free(android.socket_path);
      ANativeWindow_release(window);
      pthread_mutex_unlock(&android.mutex);
      return -ret;
   }
   android.started = true;
   while (!android.ready)
      pthread_cond_wait(&android.cond, &android.mutex);
   ret = android.status;
   pthread_mutex_unlock(&android.mutex);
   return ret;
}

static int request(int command, int interval, uint32_t handle)
{
   pthread_mutex_lock(&android.mutex);
   while (android.running && !android.stopping && android.command)
      pthread_cond_wait(&android.cond, &android.mutex);
   if (!android.running || android.stopping) {
      pthread_mutex_unlock(&android.mutex);
      return -EPIPE;
   }
   unsigned sequence = ++android.sequence;
   android.command = command;
   android.interval = interval;
   android.handle = handle;
   char byte = 1;
   if (send(android.wake[1], &byte, 1, MSG_NOSIGNAL) != 1) {
      android.command = 0;
      pthread_mutex_unlock(&android.mutex);
      return -EPIPE;
   }
   while (android.running && android.completed < sequence)
      pthread_cond_wait(&android.cond, &android.mutex);
   int result = android.running ? android.result : -EPIPE;
   pthread_mutex_unlock(&android.mutex);
   return result;
}

int vtest_android_present(uint32_t handle) { return request(1, 0, handle); }
int vtest_android_swap_interval(int interval) { return request(2, interval, 0); }

void vtest_android_stop(void)
{
   pthread_mutex_lock(&android.mutex);
   if (!android.started || android.stopping) {
      pthread_mutex_unlock(&android.mutex);
      return;
   }
   android.stopping = true;
   pthread_cond_broadcast(&android.cond);
   char byte = 1;
   send(android.wake[1], &byte, 1, MSG_NOSIGNAL);
   pthread_mutex_unlock(&android.mutex);
   pthread_join(android.thread, NULL);
   close(android.wake[0]);
   close(android.wake[1]);
   free(android.socket_path);
   ANativeWindow_release(android.window);
   pthread_mutex_lock(&android.mutex);
   android.started = false;
   android.window = NULL;
   android.socket_path = NULL;
   android.wake[0] = android.wake[1] = -1;
   pthread_mutex_unlock(&android.mutex);
}
