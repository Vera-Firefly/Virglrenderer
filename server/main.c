/*
 * Copyright 2021 Google LLC
 * SPDX-License-Identifier: MIT
 */

#include "render_context.h"
#include "render_server.h"

#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/task_policy.h>
#include <pthread/qos.h>
#endif

/* The main process is the server process.  It enters render_server_main and
 * never returns except on fatal errors.
 *
 * The server process supports only one connection currently.  It creates a
 * render_client to manage the connection.  There is a client process at the
 * other end of the connection.  When the client process requests a new
 * context to be created, the server process creates a worker.  It also sets
 * up a socket pair, with one end owned by the worker and the other end sent
 * to and owned by the client process.
 *
 * When a worker is a thread, the thread enters render_context_main directly
 * from its start function.  In this case, render_context_main must be
 * thread-safe.
 *
 * When a worker is a process,
 * - On Linux, it's a subprocess forked from the server process. It returns
 *   from render_server_main and enters render_context_main.
 * - On macOS, the worker is posix_spawn'd with --worker-context-* args.
 *   render_server_main parses these, skips the server loop, and returns
 *   with ctx_args.valid set for render_context_main.
 */
int
main(int argc, char **argv)
{
   render_log_init();

#ifdef __APPLE__
   /* A spawned process, as the server and its workers are, starts with no
    * task role, and macOS caps its threads at the default QoS class. They then
    * share the CPU equally with any busy process, and under load the guest's
    * frame rate falls by an order of magnitude. Take an application role, which
    * lifts the cap, and the user-initiated class. A new thread starts at the
    * default class, so the ring and queue threads set their own.
    */
   task_category_policy_data_t role = { .role = TASK_DEFAULT_APPLICATION };
   task_policy_set(mach_task_self(), TASK_CATEGORY_POLICY, (task_policy_t)&role,
                   TASK_CATEGORY_POLICY_COUNT);
   pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
#endif

   struct render_context_args ctx_args;
   bool ok = render_server_main(argc, argv, &ctx_args);

   /* this is a subprocess */
   if (ok && ctx_args.valid)
      ok = render_context_main(&ctx_args);

   return ok ? 0 : -1;
}
