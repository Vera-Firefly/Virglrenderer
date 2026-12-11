/**************************************************************************
 *
 * Copyright (C) 2014 Red Hat Inc.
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
#include <check.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include <virglrenderer.h>
#include "virgl_hw.h"
#include "virgl_iov.h"
#include "util/u_formats.h"
#include "util/u_format.h"
#include "testvirgl_encode.h"
#include "virgl_protocol.h"
#include "util/u_memory.h"

#include "large_shader.h"
/* test creating objects with same ID causes context err */
START_TEST(virgl_test_overlap_obj_id)
{
    int ret;
    struct virgl_context ctx;
    int ctx_handle = 1;
    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* set blend state */
    {
        struct pipe_blend_state blend;
        int blend_handle = ctx_handle;
        memset(&blend, 0, sizeof(blend));
        blend.rt[0].colormask = PIPE_MASK_RGBA;
        virgl_encode_blend_state(&ctx, blend_handle, &blend);
        virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);
    }

    /* set depth stencil alpha state */
    {
        struct pipe_depth_stencil_alpha_state dsa;
        int dsa_handle = ctx_handle;
        memset(&dsa, 0, sizeof(dsa));
        dsa.depth.writemask = 1;
        dsa.depth.func = PIPE_FUNC_LESS;
        virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
        virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);
    }
    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

#if UTIL_ARCH_LITTLE_ENDIAN
static const uint32_t test_green = 0xff00ff00;
#else
static const uint32_t test_green = 0x00ff00ff;
#endif

/* create a resource - clear it to a color, do a transfer */
START_TEST(virgl_test_clear)
{
    struct virgl_context ctx;
    struct virgl_resource res;
    struct virgl_surface surf;
    struct pipe_framebuffer_state fb_state;
    union pipe_color_union color;
    struct virgl_box box;
    int ret;
    int i;

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* init and create simple 2D resource */
    ret = testvirgl_create_backed_simple_2d_res(&res, 1, 50, 50);
    ck_assert_int_eq(ret, 0);

    /* attach resource to context */
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

    /* create a surface for the resource */
    memset(&surf, 0, sizeof(surf));
    surf.base.format = PIPE_FORMAT_B8G8R8X8_UNORM;
    surf.handle = 1;
    surf.base.texture = &res.base;

    virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);

    /* set the framebuffer state */
    fb_state.nr_cbufs = 1;
    fb_state.zsbuf = NULL;
    fb_state.cbufs[0] = &surf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* clear the resource */
    /* clear buffer to green */
    color.f[0] = 0.0;
    color.f[1] = 1.0;
    color.f[2] = 0.0;
    color.f[3] = 1.0;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &color, 0.0, 0);

    /* submit the cmd stream */
    testvirgl_ctx_send_cmdbuf(&ctx);

    /* read back the cleared values in the resource */
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.w = 5;
    box.h = 1;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(res.handle, ctx.ctx_id, 0, 50, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    /* check the returned values */
    for (i = 0; i < 5; i++) {
        uint32_t *ptr = res.iovs[0].iov_base;
        ck_assert_int_eq(ptr[i], test_green);
    }

    /* cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

    testvirgl_destroy_backed_res(&res);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_blit_simple)
{
    struct virgl_context ctx;
    struct virgl_resource res, res2;
    struct virgl_surface surf;
    struct pipe_framebuffer_state fb_state;
    union pipe_color_union color;
    struct pipe_blit_info blit;
    struct virgl_box box;
    int ret;
    int i;

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* init and create simple 2D resource */
    ret = testvirgl_create_backed_simple_2d_res(&res, 1, 50, 50);
    ck_assert_int_eq(ret, 0);

    /* init and create simple 2D resource */
    ret = testvirgl_create_backed_simple_2d_res(&res2, 2, 50, 50);
    ck_assert_int_eq(ret, 0);

    /* attach resource to context */
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res2.handle);

        /* create a surface for the resource */
    memset(&surf, 0, sizeof(surf));
    surf.base.format = PIPE_FORMAT_B8G8R8X8_UNORM;
    surf.handle = 1;
    surf.base.texture = &res.base;

    virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);

    /* set the framebuffer state */
    fb_state.nr_cbufs = 1;
    fb_state.zsbuf = NULL;
    fb_state.cbufs[0] = &surf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* clear the resource */
    /* clear buffer to green */
    color.f[0] = 0.0;
    color.f[1] = 1.0;
    color.f[2] = 0.0;
    color.f[3] = 1.0;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &color, 0.0, 0);

    memset(&blit, 0, sizeof(blit));
    blit.mask = PIPE_MASK_RGBA;
    blit.dst.format = res2.base.format;
    blit.dst.box.width = 10;
    blit.dst.box.height = 1;
    blit.dst.box.depth = 1;
    blit.src.format = res.base.format;
    blit.src.box.width = 10;
    blit.src.box.height = 1;
    blit.src.box.depth = 1;
    virgl_encode_blit(&ctx, &res2, &res, &blit);

    /* submit the cmd stream */
    testvirgl_ctx_send_cmdbuf(&ctx);

    /* read back the cleared values in the resource */
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.w = 5;
    box.h = 1;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(res2.handle, ctx.ctx_id, 0, 50, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    /* check the returned values */
    for (i = 0; i < 5; i++) {
        uint32_t *ptr = res2.iovs[0].iov_base;
        ck_assert_int_eq(ptr[i], test_green);
    }

    /* cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res2.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

    testvirgl_destroy_backed_res(&res);
    testvirgl_destroy_backed_res(&res2);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

struct vertex {
   float position[4];
   float color[4];
};

static struct vertex vertices[3] =
{
   {
      { 0.0f, -0.9f, 0.0f, 1.0f },
      { 1.0f, 0.0f, 0.0f, 1.0f }
   },
   {
      { -0.9f, 0.9f, 0.0f, 1.0f },
      { 0.0f, 1.0f, 0.0f, 1.0f }
   },
   {
      { 0.9f, 0.9f, 0.0f, 1.0f },
      { 0.0f, 0.0f, 1.0f, 1.0f }
   }
};

/* create a resource - clear it to a color, render something */
START_TEST(virgl_test_render_simple)
{
    struct virgl_context ctx;
    struct virgl_resource res;
    struct virgl_resource vbo;
    struct virgl_surface surf;
    struct pipe_framebuffer_state fb_state;
    struct pipe_vertex_element ve[2];
    struct pipe_vertex_buffer vbuf;
    int ve_handle, vs_handle, fs_handle;
    int ctx_handle = 1;
    union pipe_color_union color;
    struct virgl_box box;
    int ret;
    int tw = 300, th = 300;

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* init and create simple 2D resource */
    ret = testvirgl_create_backed_simple_2d_res(&res, 1, tw, th);
    ck_assert_int_eq(ret, 0);

    /* attach resource to context */
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

    /* create a surface for the resource */
    memset(&surf, 0, sizeof(surf));
    surf.base.format = PIPE_FORMAT_B8G8R8X8_UNORM;
    surf.handle = ctx_handle++;
    surf.base.texture = &res.base;

    virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);

    /* set the framebuffer state */
    fb_state.nr_cbufs = 1;
    fb_state.zsbuf = NULL;
    fb_state.cbufs[0] = &surf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* clear the resource */
    /* clear buffer to green */
    color.f[0] = 0.0;
    color.f[1] = 1.0;
    color.f[2] = 0.0;
    color.f[3] = 1.0;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &color, 0.0, 0);

    /* create vertex elements */
    ve_handle = ctx_handle++;
    memset(ve, 0, sizeof(ve));
    ve[0].src_offset = Offset(struct vertex, position);
    ve[0].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    ve[1].src_offset = Offset(struct vertex, color);
    ve[1].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    virgl_encoder_create_vertex_elements(&ctx, ve_handle, 2, ve);

    virgl_encode_bind_object(&ctx, ve_handle, VIRGL_OBJECT_VERTEX_ELEMENTS);

    /* create vbo */
    ret = testvirgl_create_backed_simple_buffer(&vbo, 2, sizeof(vertices), PIPE_BIND_VERTEX_BUFFER);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

    /* inline write the data to it */
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.w = sizeof(vertices);
    box.h = 1;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, &vertices, box.w, 0);

    vbuf.stride = sizeof(struct vertex);
    vbuf.buffer_offset = 0;
    vbuf.buffer = &vbo.base;
    virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

    /* create vertex shader */
    {
        struct pipe_shader_state vs;
         const char *text =
           "VERT\n"
           "DCL IN[0]\n"
           "DCL IN[1]\n"
           "DCL OUT[0], POSITION\n"
           "DCL OUT[1], COLOR\n"
           "  0: MOV OUT[1], IN[1]\n"
           "  1: MOV OUT[0], IN[0]\n"
           "  2: END\n";
         memset(&vs, 0, sizeof(vs));
         vs_handle = ctx_handle++;
         virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX,
                                   &vs, text);
         virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);
    }

    /* create fragment shader */
    {
        struct pipe_shader_state fs;
        const char *text =
            "FRAG\n"
            "DCL IN[0], COLOR, LINEAR\n"
            "DCL OUT[0], COLOR\n"
            "  0: MOV OUT[0], IN[0]\n"
            "  1: END\n";
        memset(&fs, 0, sizeof(fs));
        fs_handle = ctx_handle++;
        virgl_encode_shader_state(&ctx, fs_handle, PIPE_SHADER_FRAGMENT,
                                   &fs, text);

        virgl_encode_bind_shader(&ctx, fs_handle, PIPE_SHADER_FRAGMENT);
    }

    /* link shader */
    {
        uint32_t handles[PIPE_SHADER_TYPES];
        memset(handles, 0, sizeof(handles));
        handles[PIPE_SHADER_VERTEX] = vs_handle;
        handles[PIPE_SHADER_FRAGMENT] = fs_handle;
        virgl_encode_link_shader(&ctx, handles);
    }

    /* set blend state */
    {
        struct pipe_blend_state blend;
        int blend_handle = ctx_handle++;
        memset(&blend, 0, sizeof(blend));
        blend.rt[0].colormask = PIPE_MASK_RGBA;
        virgl_encode_blend_state(&ctx, blend_handle, &blend);
        virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);
    }

    /* set depth stencil alpha state */
    {
        struct pipe_depth_stencil_alpha_state dsa;
        int dsa_handle = ctx_handle++;
        memset(&dsa, 0, sizeof(dsa));
        dsa.depth.writemask = 1;
        dsa.depth.func = PIPE_FUNC_LESS;
        virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
        virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);
    }

    /* set rasterizer state */
    {
        struct pipe_rasterizer_state rasterizer;
        int rs_handle = ctx_handle++;
        memset(&rasterizer, 0, sizeof(rasterizer));
        rasterizer.cull_face = PIPE_FACE_NONE;
        rasterizer.half_pixel_center = 1;
        rasterizer.bottom_edge_rule = 1;
        rasterizer.depth_clip = 1;
        virgl_encode_rasterizer_state(&ctx, rs_handle, &rasterizer);
        virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);
    }

    /* set viewport state */
    {
        struct pipe_viewport_state vp;
        float znear = 0, zfar = 1.0;
        float half_w = tw / 2.0f;
        float half_h = th / 2.0f;
        float half_d = (zfar - znear) / 2.0f;

        vp.scale[0] = half_w;
        vp.scale[1] = half_h;
        vp.scale[2] = half_d;

        vp.translate[0] = half_w + 0;
        vp.translate[1] = half_h + 0;
        vp.translate[2] = half_d + znear;
        virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);
    }

    /* draw */
    {
        struct pipe_draw_info info;
        memset(&info, 0, sizeof(info));
        info.count = 3;
        info.mode = PIPE_PRIM_TRIANGLES;
        virgl_encoder_draw_vbo(&ctx, &info);
    }

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    /* create a fence */
    testvirgl_reset_fence();
    virgl_renderer_create_fence(1, ctx.ctx_id);

    do {
        int fence;

        virgl_renderer_poll();
        fence = testvirgl_get_last_fence();
        if (fence >= 1)
            break;
        nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while(1);

    /* read back the tri values in the resource */
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.w = tw;
    box.h = th;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(res.handle, ctx.ctx_id, 0, 0, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    {
        int w, h;
        bool all_cleared = true;
        uint32_t *ptr = res.iovs[0].iov_base;
        for (h = 0; h < th; h++) {
            for (w = 0; w < tw; w++) {
                if (ptr[h * tw + w] != test_green)
                    all_cleared = false;
            }
        }
        ck_assert_int_eq(all_cleared, false);
    }

    /* cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

    testvirgl_destroy_backed_res(&vbo);
    testvirgl_destroy_backed_res(&res);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

static void virgl_test_bind_images_shader(int first_layer, int last_layer, int expected_error)
{
    struct virgl_context ctx;
    struct virgl_resource res;
    struct virgl_surface surf = {0};
    int ret;
    int tw = 300, th = 300;

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* init and create simple 2D resource */
    ret = testvirgl_create_backed_simple_2d_res(&res, 1, tw, th);
    ck_assert_int_eq(ret, 0);

    /* attach resource to context */
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

    /* set the framebuffer state */
    struct pipe_framebuffer_state fb_state = {
       .nr_cbufs = 1,
       .zsbuf = NULL,
       .cbufs[0] = &surf.base
    };
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* Create shader images */
    struct vrend_image_view images[1] = {0};
    images[0].u.tex.first_layer = first_layer;
    images[0].u.tex.last_layer = last_layer;
    virgl_encoder_set_shader_images(&ctx, PIPE_SHADER_FRAGMENT, 1, 1, images, res.handle);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, expected_error);

    /* cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

    testvirgl_destroy_backed_res(&res);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}

START_TEST(virgl_test_bind_images_shader_pass)
{
    virgl_test_bind_images_shader(0, 0, 0);
}
END_TEST

START_TEST(virgl_test_bind_images_shader_fail_layers)
{
    virgl_test_bind_images_shader(1, 0, EINVAL);
}
END_TEST

/* create a resource - clear it to a color, render something */
START_TEST(virgl_test_render_geom_simple)
{
    struct virgl_context ctx;
    struct virgl_resource res;
    struct virgl_resource vbo;
    struct virgl_surface surf;
    struct pipe_framebuffer_state fb_state;
    struct pipe_vertex_element ve[2];
    struct pipe_vertex_buffer vbuf;
    int ve_handle, vs_handle, fs_handle, gs_handle;
    int ctx_handle = 1;
    union pipe_color_union color;
    struct virgl_box box;
    int ret;
    int tw = 300, th = 300;

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* Geometry shader are only available since GLSL 150 */
    uint32_t glsl_level = testvirgl_get_glsl_level_from_caps();
    if (glsl_level < 150) {
      testvirgl_fini_ctx_cmdbuf(&ctx);
      return;
    }

    /* init and create simple 2D resource */
    ret = testvirgl_create_backed_simple_2d_res(&res, 1, tw, th);
    ck_assert_int_eq(ret, 0);

    /* attach resource to context */
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

    /* create a surface for the resource */
    memset(&surf, 0, sizeof(surf));
    surf.base.format = PIPE_FORMAT_B8G8R8X8_UNORM;
    surf.handle = ctx_handle++;
    surf.base.texture = &res.base;

    virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);

    /* set the framebuffer state */
    fb_state.nr_cbufs = 1;
    fb_state.zsbuf = NULL;
    fb_state.cbufs[0] = &surf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* clear the resource */
    /* clear buffer to green */
    color.f[0] = 0.0;
    color.f[1] = 1.0;
    color.f[2] = 0.0;
    color.f[3] = 1.0;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &color, 0.0, 0);

    /* create vertex elements */
    ve_handle = ctx_handle++;
    memset(ve, 0, sizeof(ve));
    ve[0].src_offset = Offset(struct vertex, position);
    ve[0].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    ve[1].src_offset = Offset(struct vertex, color);
    ve[1].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    virgl_encoder_create_vertex_elements(&ctx, ve_handle, 2, ve);

    virgl_encode_bind_object(&ctx, ve_handle, VIRGL_OBJECT_VERTEX_ELEMENTS);

    /* create vbo */
    ret = testvirgl_create_backed_simple_buffer(&vbo, 2, sizeof(vertices), PIPE_BIND_VERTEX_BUFFER);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

    /* inline write the data to it */
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.w = sizeof(vertices);
    box.h = 1;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, &vertices, box.w, 0);

    vbuf.stride = sizeof(struct vertex);
    vbuf.buffer_offset = 0;
    vbuf.buffer = &vbo.base;
    virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

    /* create vertex shader */
    {
        struct pipe_shader_state vs;
         const char *text =
           "VERT\n"
           "DCL IN[0]\n"
           "DCL IN[1]\n"
           "DCL OUT[0], POSITION\n"
           "DCL OUT[1], GENERIC[20]\n"
           "  0: MOV OUT[1], IN[1]\n"
           "  1: MOV OUT[0], IN[0]\n"
           "  2: END\n";
         memset(&vs, 0, sizeof(vs));
         vs_handle = ctx_handle++;
         virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX,
                                   &vs, text);
         virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);
    }

    /* create geometry shader */
    {
        struct pipe_shader_state gs;
         const char *text =
           "GEOM\n"
           "PROPERTY GS_INPUT_PRIMITIVE TRIANGLES\n"
           "PROPERTY GS_OUTPUT_PRIMITIVE TRIANGLE_STRIP\n"
           "PROPERTY GS_MAX_OUTPUT_VERTICES 3\n"
           "PROPERTY GS_INVOCATIONS 1\n"
           "DCL IN[][0], POSITION\n"
           "DCL IN[][1], GENERIC[20]\n"
           "DCL OUT[0], POSITION\n"
           "DCL OUT[1], GENERIC[20]\n"
           "IMM[0] INT32 {0, 0, 0, 0}\n"
           "0:MOV OUT[0], IN[0][0]\n"
           "1:MOV OUT[1], IN[0][1]\n"
           "2:EMIT IMM[0].xxxx\n"
           "3:MOV OUT[0], IN[1][0]\n"
           "4:MOV OUT[1], IN[0][1]\n" /* copy color from input vertex 0 */
           "5:EMIT IMM[0].xxxx\n"
           "6:MOV OUT[0], IN[2][0]\n"
           "7:MOV OUT[1], IN[2][1]\n"
           "8:EMIT IMM[0].xxxx\n"
           "9:END\n";
         memset(&gs, 0, sizeof(gs));
         gs_handle = ctx_handle++;
         virgl_encode_shader_state(&ctx, gs_handle, PIPE_SHADER_GEOMETRY,
                                   &gs, text);
         virgl_encode_bind_shader(&ctx, gs_handle, PIPE_SHADER_GEOMETRY);
    }

    /* create fragment shader */
    {
        struct pipe_shader_state fs;
        const char *text =
            "FRAG\n"
            "DCL IN[0], GENERIC[20], LINEAR\n"
            "DCL OUT[0], COLOR\n"
            "  0: MOV OUT[0], IN[0]\n"
            "  1: END\n";
        memset(&fs, 0, sizeof(fs));
        fs_handle = ctx_handle++;
        virgl_encode_shader_state(&ctx, fs_handle, PIPE_SHADER_FRAGMENT,
                                   &fs, text);

        virgl_encode_bind_shader(&ctx, fs_handle, PIPE_SHADER_FRAGMENT);
    }

    /* set blend state */
    {
        struct pipe_blend_state blend;
        int blend_handle = ctx_handle++;
        memset(&blend, 0, sizeof(blend));
        blend.rt[0].colormask = PIPE_MASK_RGBA;
        virgl_encode_blend_state(&ctx, blend_handle, &blend);
        virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);
    }

    /* set depth stencil alpha state */
    {
        struct pipe_depth_stencil_alpha_state dsa;
        int dsa_handle = ctx_handle++;
        memset(&dsa, 0, sizeof(dsa));
        dsa.depth.writemask = 1;
        dsa.depth.func = PIPE_FUNC_LESS;
        virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
        virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);
    }

    /* set rasterizer state */
    {
        struct pipe_rasterizer_state rasterizer;
        int rs_handle = ctx_handle++;
        memset(&rasterizer, 0, sizeof(rasterizer));
        rasterizer.cull_face = PIPE_FACE_NONE;
        rasterizer.half_pixel_center = 1;
        rasterizer.bottom_edge_rule = 1;
        rasterizer.depth_clip = 1;
        virgl_encode_rasterizer_state(&ctx, rs_handle, &rasterizer);
        virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);
    }

    /* set viewport state */
    {
        struct pipe_viewport_state vp;
        float znear = 0, zfar = 1.0;
        float half_w = tw / 2.0f;
        float half_h = th / 2.0f;
        float half_d = (zfar - znear) / 2.0f;

        vp.scale[0] = half_w;
        vp.scale[1] = half_h;
        vp.scale[2] = half_d;

        vp.translate[0] = half_w + 0;
        vp.translate[1] = half_h + 0;
        vp.translate[2] = half_d + znear;
        virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);
    }

    /* draw */
    {
        struct pipe_draw_info info;
        memset(&info, 0, sizeof(info));
        info.count = 3;
        info.mode = PIPE_PRIM_TRIANGLES;
        virgl_encoder_draw_vbo(&ctx, &info);
    }

    testvirgl_ctx_send_cmdbuf(&ctx);

    /* create a fence */
    testvirgl_reset_fence();
    ret = virgl_renderer_create_fence(1, ctx.ctx_id);
    ck_assert_int_eq(ret, 0);

    do {
        int fence;

        virgl_renderer_poll();
        fence = testvirgl_get_last_fence();
        if (fence >= 1)
            break;
        nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while(1);

    /* read back the tri values in the resource */
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.w = tw;
    box.h = th;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(res.handle, ctx.ctx_id, 0, 0, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    {
        int w, h;
        bool all_cleared = true;
        uint32_t *ptr = res.iovs[0].iov_base;
        for (h = 0; h < th; h++) {
            for (w = 0; w < tw; w++) {
                if (ptr[h * tw + w] != test_green)
                    all_cleared = false;
            }
        }
        ck_assert_int_eq(all_cleared, false);
    }

    /* cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

    testvirgl_destroy_backed_res(&vbo);
    testvirgl_destroy_backed_res(&res);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

/* create a resource - clear it to a color, render something
 * and test transform feedback
 */
START_TEST(virgl_test_render_xfb)
{
    struct virgl_context ctx;
    struct virgl_resource res;
    struct virgl_resource vbo;
    struct virgl_resource xfb;
    struct virgl_surface surf;
    struct virgl_so_target so_target;
    struct virgl_so_target *so_target_ptr;
    struct pipe_framebuffer_state fb_state;
    struct pipe_vertex_element ve[2];
    struct pipe_vertex_buffer vbuf;
    int ve_handle, vs_handle, fs_handle, xfb_handle;
    int ctx_handle = 1;
    union pipe_color_union color;
    struct virgl_box box;
    int ret;
    int tw = 300, th = 300;

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* init and create simple 2D resource */
    ret = testvirgl_create_backed_simple_2d_res(&res, 1, tw, th);
    ck_assert_int_eq(ret, 0);

    /* attach resource to context */
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

    /* create a surface for the resource */
    memset(&surf, 0, sizeof(surf));
    surf.base.format = PIPE_FORMAT_B8G8R8X8_UNORM;
    surf.handle = ctx_handle++;
    surf.base.texture = &res.base;

    virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);

    /* set the framebuffer state */
    fb_state.nr_cbufs = 1;
    fb_state.zsbuf = NULL;
    fb_state.cbufs[0] = &surf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* clear the resource */
    /* clear buffer to green */
    color.f[0] = 0.0;
    color.f[1] = 1.0;
    color.f[2] = 0.0;
    color.f[3] = 1.0;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &color, 0.0, 0);

    /* create vertex elements */
    ve_handle = ctx_handle++;
    memset(ve, 0, sizeof(ve));
    ve[0].src_offset = Offset(struct vertex, position);
    ve[0].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    ve[1].src_offset = Offset(struct vertex, color);
    ve[1].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    virgl_encoder_create_vertex_elements(&ctx, ve_handle, 2, ve);

    virgl_encode_bind_object(&ctx, ve_handle, VIRGL_OBJECT_VERTEX_ELEMENTS);

    /* create vbo */
    ret = testvirgl_create_backed_simple_buffer(&vbo, 2, sizeof(vertices), PIPE_BIND_VERTEX_BUFFER);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

    /* inline write the data to it */
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.w = sizeof(vertices);
    box.h = 1;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, &vertices, box.w, 0);

    vbuf.stride = sizeof(struct vertex);
    vbuf.buffer_offset = 0;
    vbuf.buffer = &vbo.base;
    virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

    /* create stream output buffer */
    ret = testvirgl_create_backed_simple_buffer(&xfb, 3, 3*sizeof(vertices), PIPE_BIND_STREAM_OUTPUT);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, xfb.handle);

    /* set streamout target */
    xfb_handle = ctx_handle++;
    virgl_encoder_create_so_target(&ctx, xfb_handle, &xfb, 0, 3*sizeof(vertices));
    so_target.handle = xfb_handle;
    so_target_ptr = &so_target;
    virgl_encoder_set_so_targets(&ctx, 1, (struct pipe_stream_output_target **)&so_target_ptr, 0);

    /* create vertex shader */
    {
        struct pipe_shader_state vs;
         const char *text =
           "VERT\n"
           "DCL IN[0]\n"
           "DCL IN[1]\n"
           "DCL OUT[0], POSITION\n"
           "DCL OUT[1], COLOR\n"
           "  0: MOV OUT[1], IN[1]\n"
           "  1: MOV OUT[0], IN[0]\n"
           "  2: END\n";
         memset(&vs, 0, sizeof(vs));
         vs_handle = ctx_handle++;
         vs.stream_output.num_outputs = 1;
         vs.stream_output.stride[0] = 4;
         vs.stream_output.output[0].num_components = 4;
         virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX,
                                   &vs, text);
         virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);
    }

    /* create fragment shader */
    {
        struct pipe_shader_state fs;
        const char *text =
            "FRAG\n"
            "DCL IN[0], COLOR, LINEAR\n"
            "DCL OUT[0], COLOR\n"
            "  0: MOV OUT[0], IN[0]\n"
            "  1: END\n";
        memset(&fs, 0, sizeof(fs));
        fs_handle = ctx_handle++;
        virgl_encode_shader_state(&ctx, fs_handle, PIPE_SHADER_FRAGMENT,
                                   &fs, text);
        virgl_encode_bind_shader(&ctx, fs_handle, PIPE_SHADER_FRAGMENT);
    }

    /* set blend state */
    {
        struct pipe_blend_state blend;
        int blend_handle = ctx_handle++;
        memset(&blend, 0, sizeof(blend));
        blend.rt[0].colormask = PIPE_MASK_RGBA;
        virgl_encode_blend_state(&ctx, blend_handle, &blend);
        virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);
    }

    /* set depth stencil alpha state */
    {
        struct pipe_depth_stencil_alpha_state dsa;
        int dsa_handle = ctx_handle++;
        memset(&dsa, 0, sizeof(dsa));
        dsa.depth.writemask = 1;
        dsa.depth.func = PIPE_FUNC_LESS;
        virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
        virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);
    }

    /* set rasterizer state */
    {
        struct pipe_rasterizer_state rasterizer;
        int rs_handle = ctx_handle++;
        memset(&rasterizer, 0, sizeof(rasterizer));
        rasterizer.cull_face = PIPE_FACE_NONE;
        rasterizer.half_pixel_center = 1;
        rasterizer.bottom_edge_rule = 1;
        rasterizer.depth_clip = 1;
        virgl_encode_rasterizer_state(&ctx, rs_handle, &rasterizer);
        virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);
    }

    /* set viewport state */
    {
        struct pipe_viewport_state vp;
        float znear = 0, zfar = 1.0;
        float half_w = tw / 2.0f;
        float half_h = th / 2.0f;
        float half_d = (zfar - znear) / 2.0f;

        vp.scale[0] = half_w;
        vp.scale[1] = half_h;
        vp.scale[2] = half_d;

        vp.translate[0] = half_w + 0;
        vp.translate[1] = half_h + 0;
        vp.translate[2] = half_d + znear;
        virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);
    }

    /* draw */
    {
        struct pipe_draw_info info;
        memset(&info, 0, sizeof(info));
        info.count = 3;
        info.mode = PIPE_PRIM_TRIANGLES;
        virgl_encoder_draw_vbo(&ctx, &info);
    }

    testvirgl_ctx_send_cmdbuf(&ctx);

    /* create a fence */
    testvirgl_reset_fence();
    ret = virgl_renderer_create_fence(1, ctx.ctx_id);
    ck_assert_int_eq(ret, 0);

    do {
        int fence;

        virgl_renderer_poll();
        fence = testvirgl_get_last_fence();
        if (fence >= 1)
            break;
        nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while(1);

    /* read back the tri values in the resource */
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.w = tw;
    box.h = th;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(res.handle, ctx.ctx_id, 0, 0, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    {
        int w, h;
        bool all_cleared = true;
        uint32_t *ptr = res.iovs[0].iov_base;
        for (h = 0; h < th; h++) {
            for (w = 0; w < tw; w++) {
                if (ptr[h * tw + w] != test_green)
                    all_cleared = false;
            }
        }
        ck_assert_int_eq(all_cleared, false);
    }

    /* cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

    testvirgl_destroy_backed_res(&xfb);
    testvirgl_destroy_backed_res(&vbo);
    testvirgl_destroy_backed_res(&res);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

/* send a large shader across */
START_TEST(virgl_test_large_shader)
{
   int ret;
   struct virgl_context ctx;
   int ctx_handle = 1;
   int fs_handle;
   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   /* create large fragment shader */
   {
      struct pipe_shader_state fs;
      const char *text = large_frag;

      memset(&fs, 0, sizeof(fs));
      fs_handle = ctx_handle++;
      virgl_encode_shader_state(&ctx, fs_handle, PIPE_SHADER_FRAGMENT,
                                &fs, text);

      virgl_encode_bind_shader(&ctx, fs_handle, PIPE_SHADER_FRAGMENT);
   }

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_set_viewport_state)
{
   struct virgl_context ctx;
   int ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   struct pipe_viewport_state vp[PIPE_MAX_VIEWPORTS];
   int start_slot = 0;
   int viewports_count = 1;

   /* Filling the struct with real values is actually not needed, clearing to 0 should suffice if we
       don't want to re-use the context  for more drawing */
   int tw = 300, th = 300;

   float znear = 0, zfar = 1.0;
   float half_w = tw / 2.0f;
   float half_h = th / 2.0f;
   float half_d = (zfar - znear) / 2.0f;

   vp[0].scale[0] = half_w;
   vp[0].scale[1] = half_h;
   vp[0].scale[2] = half_d;

   vp[0].translate[0] = half_w + 0;
   vp[0].translate[1] = half_h + 0;
   vp[0].translate[2] = half_d + znear;

   /* Here we are in range, no error expected */
   ret = virgl_encoder_set_viewport_states(&ctx, start_slot, viewports_count, vp);
   ck_assert_int_eq(ret, 0);

   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);

   /* Too many viewports */
   viewports_count = PIPE_MAX_VIEWPORTS + 1;

   ret = virgl_encoder_set_viewport_states(&ctx, start_slot, viewports_count, vp);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* Using too large index to place viewport */
   start_slot = PIPE_MAX_VIEWPORTS;
   viewports_count = 1;

   ret = virgl_encoder_set_viewport_states(&ctx, start_slot, viewports_count, vp);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* Combination of previous conditions */
   start_slot = 2;
   viewports_count = PIPE_MAX_VIEWPORTS + 1;

   ret = virgl_encoder_set_viewport_states(&ctx, start_slot, viewports_count, vp);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_decode_set_scissor_state)
{
   struct virgl_context ctx;
   int ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   struct pipe_scissor_state ss[PIPE_MAX_VIEWPORTS + 1] = {0};

   int start_slot = 0;
   int scissors_count = 2;

   /* Here we are using correct values, no error expected */
   ret = virgl_encoder_set_scissor_state(&ctx, start_slot, scissors_count, ss);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);

   /* Too many scissors for viewports */
   start_slot = 0;
   scissors_count = PIPE_MAX_VIEWPORTS + 1;

   ret = virgl_encoder_set_scissor_state(&ctx, start_slot, scissors_count, ss);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* Using too large index to place scissors */
   start_slot = PIPE_MAX_VIEWPORTS;
   scissors_count = 2;

   ret = virgl_encoder_set_scissor_state(&ctx, start_slot, scissors_count, ss);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* Combination of previous conditions */
   start_slot = 2;
   scissors_count = PIPE_MAX_VIEWPORTS + 1 - 2;

   ret = virgl_encoder_set_scissor_state(&ctx, start_slot, scissors_count, ss);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_decode_set_constant_buffer)
{
   struct virgl_context ctx;
   int ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   uint8_t constant_buffer[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };

   /* Here we are using correct values, no error expected */
   ret = virgl_encoder_write_constant_buffer(&ctx, PIPE_SHADER_VERTEX, 1, 10, constant_buffer);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);

   /* Sending a NULL constant buffer */
   ret = virgl_encoder_write_constant_buffer(&ctx, PIPE_SHADER_FRAGMENT, 2, 0, NULL);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);
   ctx.cbuf->cdw = 0;

   /* Sending constant for non-existing shader type */
   ret = virgl_encoder_write_constant_buffer(&ctx, PIPE_SHADER_INVALID, 4, 10, constant_buffer);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_decode_bind_sampler_states)
{
   struct virgl_context ctx;
   int ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   uint32_t handles[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };

   /* Here we are using correct values, no error expected */
   ret = virgl_encode_bind_sampler_states(&ctx, PIPE_SHADER_VERTEX, 0, 10, handles);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);

   /* Sending constant for non-existing shader type */
   ret = virgl_encode_bind_sampler_states(&ctx, PIPE_SHADER_INVALID, 0, 10, handles);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_encode_sampler_view)
{
   struct virgl_context ctx;
   int ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   struct pipe_sampler_view state = {
       .format = VIRGL_FORMAT_B8G8R8A8_UNORM
   };

   struct virgl_resource res;
   struct virgl_resource res2;

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res, 1, 50, 50);
   ck_assert_int_eq(ret, 0);

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res2, 2, 50, 50);
   ck_assert_int_eq(ret, 0);

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

   /* Here we are using correct values, no error expected */
   ret = virgl_encode_sampler_view(&ctx, res.handle,
                                   &res,
                                   &state);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);

   /* Sending illegal format */
   state.format = VIRGL_FORMAT_NONE;
   ret = virgl_encode_sampler_view(&ctx, res2.handle,
                                   &res2,
                                   &state);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* Sending illegal format */
   state.format = VIRGL_FORMAT_MAX;
   ret = virgl_encode_sampler_view(&ctx, res2.handle,
                                   &res2,
                                   &state);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* Sending illegal sampler view target */
   state.format = VIRGL_FORMAT_B8G8R8A8_UNORM | PIPE_MAX_TEXTURE_TYPES << 24;
   ret = virgl_encode_sampler_view(&ctx, res2.handle,
                                   &res2,
                                   &state);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   testvirgl_destroy_backed_res(&res);
   testvirgl_destroy_backed_res(&res2);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_encode_sampler_view_fail_layers)
{
   struct virgl_context ctx;
   int ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   struct pipe_sampler_view state1, state2;

   memset(&state1, 0, sizeof(state1));
   memset(&state2, 0, sizeof(state2));

   struct virgl_resource res;
   struct virgl_resource res2;

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res, 1, 50, 50);
   ck_assert_int_eq(ret, 0);

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res2, 2, 50, 50);
   ck_assert_int_eq(ret, 0);

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

   /* Try to hit limits of layers */
   state1.format = VIRGL_FORMAT_B8G8R8A8_UNORM;
   state1.u.tex.first_layer = 2;
   state1.u.tex.last_layer = 0;

   ret = virgl_encode_sampler_view(&ctx, res.handle,
                                   &res,
                                   &state1);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* Try to hit limits of levels */
   state2.format = VIRGL_FORMAT_B8G8R8A8_UNORM;
   state2.u.tex.first_level = 2;
   state2.u.tex.last_level = 0;

   ret = virgl_encode_sampler_view(&ctx, res.handle,
                                   &res,
                                   &state2);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   testvirgl_destroy_backed_res(&res);
   testvirgl_destroy_backed_res(&res2);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_encode_sampler_view_texture_buffer)
{
   struct virgl_context ctx;
   int ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   struct pipe_sampler_view state1;

   memset(&state1, 0, sizeof(state1));

   struct virgl_resource res = {0};

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_buffer(&res, 1, 50, PIPE_BIND_SAMPLER_VIEW);
   ck_assert_int_eq(ret, 0);

   state1.format = PIPE_FORMAT_R8_UNORM;
   state1.u.buf.first_element = 0;
   state1.u.buf.last_element = 2;

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

   ret = virgl_encode_sampler_view(&ctx, res.handle,
                                   &res,
                                   &state1);
   ck_assert_int_eq(ret, 0);
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);

   testvirgl_destroy_backed_res(&res);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

static void test_create_surface(enum pipe_format format, int expected_error)
{
   struct virgl_context ctx;
   struct virgl_resource res;
   struct virgl_surface surf;
   int ret;

   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res, 1, 50, 50);
   ck_assert_int_eq(ret, 0);

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

   /* create a surface for the resource */
   memset(&surf, 0, sizeof(surf));
   surf.base.format = format;
   surf.handle = 1;
   surf.base.texture = &res.base;

   ret = virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);
   ck_assert_int_eq(ret, 0);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, expected_error);

   /* cleanup */
   virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

   /* Check usage with illegal resource */
   ret = virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);
   ck_assert_int_eq(ret, 0);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   testvirgl_destroy_backed_res(&res);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}

START_TEST(virgl_test_create_surface_pass)
{
   test_create_surface(VIRGL_FORMAT_B8G8R8A8_UNORM, 0);
}
END_TEST

START_TEST(virgl_test_create_surface_fail_format)
{
   test_create_surface(VIRGL_FORMAT_MAX, EINVAL);
}
END_TEST

START_TEST(virgl_test_create_surface_fail_layers)
{
   struct virgl_context ctx;
   struct virgl_resource res;
   struct virgl_surface surf;
   int ret;

   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res, 1, 50, 50);
   ck_assert_int_eq(ret, 0);

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

   /* create a surface for the resource */
   memset(&surf, 0, sizeof(surf));
   surf.base.format = VIRGL_FORMAT_B8G8R8A8_UNORM;
   surf.handle = 1;
   surf.base.texture = &res.base;
   surf.base.u.tex.first_layer = 2;
   surf.base.u.tex.last_layer = 0;

   ret = virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);
   ck_assert_int_eq(ret, 0);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* cleanup */
   virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

   testvirgl_destroy_backed_res(&res);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_query)
{
   struct virgl_context ctx;
   struct virgl_resource res = {0};
   struct virgl_resource qbo = {0};
   int ret;

   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_buffer(&res, 1, 50, VIRGL_BIND_CUSTOM);
   ck_assert_int_eq(ret, 0);

   ret = testvirgl_create_backed_simple_buffer(&qbo, 2, 50, VIRGL_BIND_QUERY_BUFFER);
   ck_assert_int_eq(ret, 0);

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, qbo.handle);

   virgl_encoder_create_query(&ctx, 2000, 0, &res, 0);
   virgl_encoder_begin_query(&ctx, 2000);
   virgl_encoder_end_query(&ctx, 2000);
   virgl_encoder_get_query_result(&ctx, 2000, 1);
   virgl_encoder_get_query_result_qbo(&ctx, 2000, qbo.handle, 1, 4, 100, 0);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);

   virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

   /* Try with invalid resource */
   virgl_encoder_create_query(&ctx, 100, 0, &res, 0);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   virgl_encoder_begin_query(&ctx, 100);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   virgl_encoder_end_query(&ctx, 100);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   virgl_encoder_get_query_result(&ctx, 100, 1);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   virgl_encoder_get_query_result_qbo(&ctx, 100, qbo.handle, 1, 4, 100, 0);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* cleanup */
   testvirgl_destroy_backed_res(&res);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

static void test_vertex_elements(int ve_num, int expected_error)
{
   struct virgl_context ctx;
   struct pipe_vertex_element ve[PIPE_MAX_ATTRIBS+1];

   int ret;

   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   /* create vertex elements */
   memset(ve, 0, sizeof(ve));

  for (int i = 0; i < ve_num;i++) {
     ve[i].src_offset = sizeof(float[4])* i;
     ve[i].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
  }

   virgl_encoder_create_vertex_elements(&ctx, 2000, ve_num, ve);

   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, expected_error);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}

START_TEST(virgl_test_create_vertex_elements_pass)
{
   test_vertex_elements(PIPE_MAX_ATTRIBS, 0);
}
END_TEST

START_TEST(virgl_test_create_vertex_elements_fail)
{
   test_vertex_elements(PIPE_MAX_ATTRIBS + 1, EINVAL);
}
END_TEST

static void test_create_shader(enum pipe_shader_type type, int expected_error)
{
   struct virgl_context ctx;

   int ret;

   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   struct pipe_shader_state vs;
   const char *text =
       "VERT\n"
       "DCL IN[0]\n"
       "DCL IN[1]\n"
       "DCL OUT[0], POSITION\n"
       "DCL OUT[1], COLOR\n"
       "  0: MOV OUT[1], IN[1]\n"
       "  1: MOV OUT[0], IN[0]\n"
       "  2: END\n";
   memset(&vs, 0, sizeof(vs));
   vs.stream_output.num_outputs = 1;
   vs.stream_output.stride[0] = 4;
   vs.stream_output.output[0].num_components = 4;
   virgl_encode_shader_state(&ctx, 2000, type,
                             &vs, text);

   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, expected_error);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}

START_TEST(virgl_test_create_shader_pass)
{
   test_create_shader(PIPE_SHADER_VERTEX, 0);
}
END_TEST

START_TEST(virgl_test_create_shader_fail)
{
   test_create_shader(PIPE_SHADER_TYPES, EINVAL);
}
END_TEST

/* create a resource - clear it to a color, do a transfer */
START_TEST(virgl_test_clear_texture)
{
   struct virgl_context ctx;
   struct virgl_resource res;
   union pipe_color_union color;
   struct virgl_box box;
   int ret;

   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res, 1, 50, 50);
   ck_assert_int_eq(ret, 0);

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

   /* clear the resource */
   /* clear buffer to green */
   color.f[0] = 0.0;
   color.f[1] = 1.0;
   color.f[2] = 0.0;
   color.f[3] = 1.0;
   box.x = 0;
   box.y = 0;
   box.z = 0;
   box.w = 5;
   box.h = 1;
   box.d = 1;

   ret = virgl_encoder_clear_texture(&ctx, res.handle, 0, box, &color);
   ck_assert_int_eq(ret, 0);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, 0);

   /* Check usage with illegal resource */
   virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

   ret = virgl_encoder_clear_texture(&ctx, res.handle, 0, box, &color);
   ck_assert_int_eq(ret, 0);

   /* submit the cmd stream */
   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, EINVAL);

   /* cleanup */
   testvirgl_destroy_backed_res(&res);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

static void test_draw_vbo_unified(uint32_t indirect_handle, uint32_t indirect_draw_count_handle, int expected_error)
{
   struct virgl_context ctx;
   struct virgl_resource res;
   struct virgl_resource vbo;
   struct pipe_vertex_buffer vbuf;
   int ret;
   int tw = 300, th = 300;
   int vs_handle, fs_handle;
   int ctx_handle = 1;
   union pipe_color_union color;

   struct virgl_surface surf;
   struct pipe_framebuffer_state fb_state;
   struct virgl_box box;

   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res, 1, tw, th);
   ck_assert_int_eq(ret, 0);

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

   /* create a surface for the resource */
   memset(&surf, 0, sizeof(surf));
   surf.base.format = PIPE_FORMAT_B8G8R8X8_UNORM;
   surf.handle = ctx_handle++;
   surf.base.texture = &res.base;

   virgl_encoder_create_surface(&ctx, surf.handle, &res, &surf.base);

   /* set the framebuffer state */
   fb_state.nr_cbufs = 1;
   fb_state.zsbuf = NULL;
   fb_state.cbufs[0] = &surf.base;
   virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

   /* clear the resource */
   /* clear buffer to green */
   color.f[0] = 0.0;
   color.f[1] = 1.0;
   color.f[2] = 0.0;
   color.f[3] = 1.0;
   virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &color, 0.0, 0);


   /* create vbo */
   ret = testvirgl_create_backed_simple_buffer(&vbo, 2, sizeof(vertices), PIPE_BIND_VERTEX_BUFFER);
   ck_assert_int_eq(ret, 0);
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

   /* inline write the data to it */
   box.x = 0;
   box.y = 0;
   box.z = 0;
   box.w = sizeof(vertices);
   box.h = 1;
   box.d = 1;
   virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, &vertices, box.w, 0);

   vbuf.stride = sizeof(struct vertex);
   vbuf.buffer_offset = 0;
   vbuf.buffer = &vbo.base;
   virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

   /* create vertex shader */
   {
     struct pipe_shader_state vs;
     const char *text =
         "VERT\n"
         "DCL IN[0]\n"
         "DCL IN[1]\n"
         "DCL OUT[0], POSITION\n"
         "DCL OUT[1], COLOR\n"
         "  0: MOV OUT[1], IN[1]\n"
         "  1: MOV OUT[0], IN[0]\n"
         "  2: END\n";
     memset(&vs, 0, sizeof(vs));
     vs_handle = ctx_handle++;
     virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX,
                               &vs, text);
     virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);
   }

   /* create fragment shader */
   {
     struct pipe_shader_state fs;
     const char *text =
         "FRAG\n"
         "DCL IN[0], COLOR, LINEAR\n"
         "DCL OUT[0], COLOR\n"
         "  0: MOV OUT[0], IN[0]\n"
         "  1: END\n";
     memset(&fs, 0, sizeof(fs));
     fs_handle = ctx_handle++;
     virgl_encode_shader_state(&ctx, fs_handle, PIPE_SHADER_FRAGMENT,
                               &fs, text);

     virgl_encode_bind_shader(&ctx, fs_handle, PIPE_SHADER_FRAGMENT);
   }

   /* link shader */
   {
     uint32_t handles[PIPE_SHADER_TYPES];
     memset(handles, 0, sizeof(handles));
     handles[PIPE_SHADER_VERTEX] = vs_handle;
     handles[PIPE_SHADER_FRAGMENT] = fs_handle;
     virgl_encode_link_shader(&ctx, handles);
   }

   /* set blend state */
   {
     struct pipe_blend_state blend;
     int blend_handle = ctx_handle++;
     memset(&blend, 0, sizeof(blend));
     blend.rt[0].colormask = PIPE_MASK_RGBA;
     virgl_encode_blend_state(&ctx, blend_handle, &blend);
     virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);
   }

   /* set depth stencil alpha state */
   {
     struct pipe_depth_stencil_alpha_state dsa;
     int dsa_handle = ctx_handle++;
     memset(&dsa, 0, sizeof(dsa));
     dsa.depth.writemask = 1;
     dsa.depth.func = PIPE_FUNC_LESS;
     virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
     virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);
   }

   /* set rasterizer state */
   {
     struct pipe_rasterizer_state rasterizer;
     int rs_handle = ctx_handle++;
     memset(&rasterizer, 0, sizeof(rasterizer));
     rasterizer.cull_face = PIPE_FACE_NONE;
     rasterizer.half_pixel_center = 1;
     rasterizer.bottom_edge_rule = 1;
     rasterizer.depth_clip = 1;
     virgl_encode_rasterizer_state(&ctx, rs_handle, &rasterizer);
     virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);
   }

   /* set viewport state */
   {
     struct pipe_viewport_state vp;
     float znear = 0, zfar = 1.0;
     float half_w = tw / 2.0f;
     float half_h = th / 2.0f;
     float half_d = (zfar - znear) / 2.0f;

     vp.scale[0] = half_w;
     vp.scale[1] = half_h;
     vp.scale[2] = half_d;

     vp.translate[0] = half_w + 0;
     vp.translate[1] = half_h + 0;
     vp.translate[2] = half_d + znear;
     virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);
   }

   /* draw */
   {
     struct pipe_draw_info info;
     memset(&info, 0, sizeof(info));
     info.count = 3;
     info.mode = PIPE_PRIM_TRIANGLES;
     virgl_encoder_draw_vbo_indirect(&ctx, &info, indirect_handle, indirect_draw_count_handle);
   }

   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, expected_error);

   /* cleanup */
   virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

   testvirgl_destroy_backed_res(&vbo);
   testvirgl_destroy_backed_res(&res);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}

START_TEST(virgl_test_draw_vbo_pass)
{
   test_draw_vbo_unified(0, 0, 0);
}
END_TEST

START_TEST(virgl_test_draw_vbo_fail_indirect_missing_handle)
{
   test_draw_vbo_unified(1000, 2000, EINVAL);
}
END_TEST

START_TEST(virgl_test_draw_vbo_fail_not_recoverable)
{
   struct virgl_context ctx;
   struct virgl_resource res;
   struct virgl_resource vbo;
   struct pipe_vertex_buffer vbuf;
   int ret;
   int tw = 300, th = 300;

   ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
   ck_assert_int_eq(ret, 0);

   /* init and create simple 2D resource */
   ret = testvirgl_create_backed_simple_2d_res(&res, 1, tw, th);
   ck_assert_int_eq(ret, 0);

   /* attach resource to context */
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, res.handle);

   /* create vbo */

   ret = testvirgl_create_backed_simple_buffer(&vbo, 2, sizeof(vertices), PIPE_BIND_VERTEX_BUFFER);
   ck_assert_int_eq(ret, 0);
   virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

   vbuf.stride = sizeof(struct vertex);
   vbuf.buffer_offset = 0;
   vbuf.buffer = &vbo.base;
   virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

   /* create not recoverable state */
   virgl_renderer_ctx_detach_resource(ctx.ctx_id, vbo.handle);

   /* draw */
   {
     struct pipe_draw_info info;
     memset(&info, 0, sizeof(info));
     info.count = 3;
     info.mode = PIPE_PRIM_TRIANGLES;
     virgl_encoder_draw_vbo_indirect(&ctx, &info, 0, 0);
   }

   ret = testvirgl_ctx_send_cmdbuf(&ctx);
   ck_assert_int_eq(ret, ENOTRECOVERABLE);

   /* cleanup */
   virgl_renderer_ctx_detach_resource(ctx.ctx_id, res.handle);

   testvirgl_destroy_backed_res(&vbo);
   testvirgl_destroy_backed_res(&res);

   testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

static void virgl_encode_clear_surface(struct virgl_context *ctx,
                                       uint32_t surf_handle,
                                       unsigned buffers,
                                       const union pipe_color_union *color,
                                       unsigned dstx, unsigned dsty,
                                       unsigned width, unsigned height)
{
   virgl_encoder_write_dword(ctx->cbuf, VIRGL_CMD0(VIRGL_CCMD_CLEAR_SURFACE, 0, VIRGL_CLEAR_SURFACE_SIZE));
   virgl_encoder_write_dword(ctx->cbuf, VIRGL_CLEAR_SURFACE_S0_BUFFERS(buffers));
   virgl_encoder_write_dword(ctx->cbuf, surf_handle);
   for (int i = 0; i < 4; i++)
      virgl_encoder_write_dword(ctx->cbuf, color->ui[i]);
   virgl_encoder_write_dword(ctx->cbuf, dstx);
   virgl_encoder_write_dword(ctx->cbuf, dsty);
   virgl_encoder_write_dword(ctx->cbuf, width);
   virgl_encoder_write_dword(ctx->cbuf, height);
}

START_TEST(virgl_test_s8_uint_stencil_clear_and_draw)
{
    struct virgl_context ctx;
    struct virgl_resource cb_res, zs_res, vbo;
    struct virgl_surface cbsurf, zsurf;
    struct virgl_renderer_resource_create_args cb_args, zs_args;
    struct pipe_framebuffer_state fb_state;
    struct pipe_vertex_element ve[1];
    struct pipe_vertex_buffer vbuf;
    int ve_handle, vs_handle, fs_green_handle, fs_blue_handle;
    int blend_handle, dsa_handle, rs_handle;
    int ctx_handle = 1;
    union pipe_color_union red_color, ds_color;
    struct virgl_box box;
    uint32_t handles[PIPE_SHADER_TYPES];
    int ret;

    static const float draw_verts[3][4] = {
       { -1.0f, -1.0f, 0.0f, 1.0f },
       {  3.0f, -1.0f, 0.0f, 1.0f },
       { -1.0f,  3.0f, 0.0f, 1.0f },
    };

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* 1. Create color resource PIPE_FORMAT_B8G8R8A8_UNORM */
    memset(&cb_args, 0, sizeof(cb_args));
    cb_args.handle = 1;
    cb_args.target = PIPE_TEXTURE_2D;
    cb_args.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    cb_args.bind = PIPE_BIND_RENDER_TARGET | PIPE_BIND_SAMPLER_VIEW;
    cb_args.width = 50;
    cb_args.height = 50;
    cb_args.depth = 1;
    cb_args.array_size = 1;
    ret = virgl_renderer_resource_create(&cb_args, NULL, 0);
    ck_assert_int_eq(ret, 0);
    cb_res.handle = cb_args.handle;
    cb_res.base.target = cb_args.target;
    cb_res.base.format = cb_args.format;
    uint32_t cb_size = cb_args.width * cb_args.height * util_format_get_blocksize(cb_res.base.format);
    cb_res.iovs = malloc(sizeof(struct iovec));
    cb_res.iovs[0].iov_base = malloc(cb_size);
    cb_res.iovs[0].iov_len = cb_size;
    cb_res.niovs = 1;
    virgl_renderer_resource_attach_iov(cb_res.handle, cb_res.iovs, cb_res.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, cb_res.handle);

    memset(&cbsurf, 0, sizeof(cbsurf));
    cbsurf.base.format = cb_args.format;
    cbsurf.handle = ctx_handle++;
    cbsurf.base.texture = &cb_res.base;
    virgl_encoder_create_surface(&ctx, cbsurf.handle, &cb_res, &cbsurf.base);

    /* 2. Create depth/stencil resource PIPE_FORMAT_S8_UINT */
    memset(&zs_args, 0, sizeof(zs_args));
    zs_args.handle = 2;
    zs_args.target = PIPE_TEXTURE_2D;
    zs_args.format = PIPE_FORMAT_S8_UINT;
    zs_args.bind = PIPE_BIND_DEPTH_STENCIL;
    zs_args.width = 50;
    zs_args.height = 50;
    zs_args.depth = 1;
    zs_args.array_size = 1;
    ret = virgl_renderer_resource_create(&zs_args, NULL, 0);
    ck_assert_int_eq(ret, 0);
    zs_res.handle = zs_args.handle;
    zs_res.base.target = zs_args.target;
    zs_res.base.format = zs_args.format;
    uint32_t zs_size = zs_args.width * zs_args.height * util_format_get_blocksize(zs_res.base.format);
    zs_res.iovs = malloc(sizeof(struct iovec));
    zs_res.iovs[0].iov_base = malloc(zs_size);
    zs_res.iovs[0].iov_len = zs_size;
    zs_res.niovs = 1;
    virgl_renderer_resource_attach_iov(zs_res.handle, zs_res.iovs, zs_res.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, zs_res.handle);

    memset(&zsurf, 0, sizeof(zsurf));
    zsurf.base.format = zs_args.format;
    zsurf.handle = ctx_handle++;
    zsurf.base.texture = &zs_res.base;
    virgl_encoder_create_surface(&ctx, zsurf.handle, &zs_res, &zsurf.base);

    /* 3. Bind framebuffer state */
    memset(&fb_state, 0, sizeof(fb_state));
    fb_state.nr_cbufs = 1;
    fb_state.cbufs[0] = &cbsurf.base;
    fb_state.zsbuf = &zsurf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* 4. Clear color to red and stencil to 0 */
    red_color.f[0] = 1.0f;
    red_color.f[1] = 0.0f;
    red_color.f[2] = 0.0f;
    red_color.f[3] = 1.0f;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0 | PIPE_CLEAR_STENCIL, &red_color, 0.0, 0);

    /* Also test VIRGL_CCMD_CLEAR_SURFACE on zsurf */
    memset(&ds_color, 0, sizeof(ds_color));
    ds_color.ui[3] = 1; /* stencil = 1 */
    virgl_encode_clear_surface(&ctx, zsurf.handle, PIPE_CLEAR_STENCIL, &ds_color, 0, 0, 50, 50);

    /* 5. Set up vertex buffer and elements */
    ve_handle = ctx_handle++;
    memset(ve, 0, sizeof(ve));
    ve[0].src_offset = 0;
    ve[0].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    virgl_encoder_create_vertex_elements(&ctx, ve_handle, 1, ve);
    virgl_encode_bind_object(&ctx, ve_handle, VIRGL_OBJECT_VERTEX_ELEMENTS);

    ret = testvirgl_create_backed_simple_buffer(&vbo, 3, sizeof(draw_verts), PIPE_BIND_VERTEX_BUFFER);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

    memset(&box, 0, sizeof(box));
    box.w = sizeof(draw_verts);
    box.h = 1;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, draw_verts, box.w, 0);

    memset(&vbuf, 0, sizeof(vbuf));
    vbuf.stride = 4 * sizeof(float);
    vbuf.buffer_offset = 0;
    vbuf.buffer = &vbo.base;
    virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

    /* 6. Shaders */
    {
       struct pipe_shader_state vs;
       const char *vs_text =
          "VERT\n"
          "DCL IN[0]\n"
          "DCL OUT[0], POSITION\n"
          "  0: MOV OUT[0], IN[0]\n"
          "  1: END\n";
       memset(&vs, 0, sizeof(vs));
       vs_handle = ctx_handle++;
       virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX, &vs, vs_text);
       virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);
    }
    {
       struct pipe_shader_state fs;
       const char *fs_text =
          "FRAG\n"
          "DCL OUT[0], COLOR\n"
          "IMM[0] FLT32 { 0.0, 1.0, 0.0, 1.0 }\n"
          "  0: MOV OUT[0], IMM[0]\n"
          "  1: END\n";
       memset(&fs, 0, sizeof(fs));
       fs_green_handle = ctx_handle++;
       virgl_encode_shader_state(&ctx, fs_green_handle, PIPE_SHADER_FRAGMENT, &fs, fs_text);
    }
    {
       struct pipe_shader_state fs;
       const char *fs_text =
          "FRAG\n"
          "DCL OUT[0], COLOR\n"
          "IMM[0] FLT32 { 0.0, 0.0, 1.0, 1.0 }\n"
          "  0: MOV OUT[0], IMM[0]\n"
          "  1: END\n";
       memset(&fs, 0, sizeof(fs));
       fs_blue_handle = ctx_handle++;
       virgl_encode_shader_state(&ctx, fs_blue_handle, PIPE_SHADER_FRAGMENT, &fs, fs_text);
    }

    /* 7. Blend state */
    blend_handle = ctx_handle++;
    struct pipe_blend_state blend;
    memset(&blend, 0, sizeof(blend));
    blend.rt[0].colormask = PIPE_MASK_RGBA;
    virgl_encode_blend_state(&ctx, blend_handle, &blend);
    virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);

    /* 8. Depth Stencil Alpha state: stencil test EQUAL */
    dsa_handle = ctx_handle++;
    struct pipe_depth_stencil_alpha_state dsa;
    memset(&dsa, 0, sizeof(dsa));
    dsa.stencil[0].enabled = 1;
    dsa.stencil[0].func = PIPE_FUNC_EQUAL;
    dsa.stencil[0].valuemask = 0xff;
    dsa.stencil[0].writemask = 0xff;
    virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
    virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);

    /* 9. Rasterizer state */
    rs_handle = ctx_handle++;
    struct pipe_rasterizer_state rasterizer;
    memset(&rasterizer, 0, sizeof(rasterizer));
    rasterizer.cull_face = PIPE_FACE_NONE;
    rasterizer.half_pixel_center = 1;
    rasterizer.bottom_edge_rule = 1;
    rasterizer.depth_clip = 1;
    virgl_encode_rasterizer_state(&ctx, rs_handle, &rasterizer);
    virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);

    /* 10. Viewport state */
    struct pipe_viewport_state vp;
    memset(&vp, 0, sizeof(vp));
    vp.scale[0] = 25.0f;
    vp.scale[1] = 25.0f;
    vp.scale[2] = 0.5f;
    vp.translate[0] = 25.0f;
    vp.translate[1] = 25.0f;
    vp.translate[2] = 0.5f;
    virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);

    /* 11. Draw 1: green with stencil_ref = 1 (should PASS: 1 == 1) */
    struct pipe_stencil_ref sref1 = { .ref_value = {1, 1} };
    virgl_encoder_set_stencil_ref(&ctx, &sref1);
    virgl_encode_bind_shader(&ctx, fs_green_handle, PIPE_SHADER_FRAGMENT);
    memset(handles, 0, sizeof(handles));
    handles[PIPE_SHADER_VERTEX] = vs_handle;
    handles[PIPE_SHADER_FRAGMENT] = fs_green_handle;
    virgl_encode_link_shader(&ctx, handles);

    struct pipe_draw_info info;
    memset(&info, 0, sizeof(info));
    info.count = 3;
    info.mode = PIPE_PRIM_TRIANGLES;
    virgl_encoder_draw_vbo(&ctx, &info);

    /* 12. Draw 2: blue with stencil_ref = 2 (should FAIL stencil test: 2 != 1) */
    struct pipe_stencil_ref sref2 = { .ref_value = {2, 2} };
    virgl_encoder_set_stencil_ref(&ctx, &sref2);
    virgl_encode_bind_shader(&ctx, fs_blue_handle, PIPE_SHADER_FRAGMENT);
    handles[PIPE_SHADER_FRAGMENT] = fs_blue_handle;
    virgl_encode_link_shader(&ctx, handles);

    virgl_encoder_draw_vbo(&ctx, &info);

    /* Send command buffer and sync fence */
    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(1, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 1)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    /* Read back pixel (0, 0) and assert green */
    memset(&box, 0, sizeof(box));
    box.w = 1;
    box.h = 1;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(cb_res.handle, ctx.ctx_id, 0, 0, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    uint32_t *ptr = cb_res.iovs[0].iov_base;
    ck_assert_uint_eq(ptr[0], test_green);

    /* Cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, cb_res.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, zs_res.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, vbo.handle);

    testvirgl_destroy_backed_res(&vbo);
    testvirgl_destroy_backed_res(&zs_res);
    testvirgl_destroy_backed_res(&cb_res);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_clear_partial_integer_mrt)
{
    struct virgl_context ctx;
    struct virgl_resource res0, res1;
    struct virgl_surface surf0, surf1;
    struct virgl_renderer_resource_create_args args0, args1;
    struct pipe_framebuffer_state fb_state;
    union pipe_color_union zero_color, uint_color;
    struct pipe_box box;
    uint32_t res_size;
    int ret;

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* 1. Create res0 (PIPE_FORMAT_R32G32B32A32_UINT, 4x4) */
    memset(&args0, 0, sizeof(args0));
    args0.handle = 1;
    args0.target = PIPE_TEXTURE_2D;
    args0.format = PIPE_FORMAT_R32G32B32A32_UINT;
    args0.bind = PIPE_BIND_RENDER_TARGET | PIPE_BIND_SAMPLER_VIEW;
    args0.width = 4;
    args0.height = 4;
    args0.depth = 1;
    args0.array_size = 1;
    ret = virgl_renderer_resource_create(&args0, NULL, 0);
    ck_assert_int_eq(ret, 0);
    res0.handle = args0.handle;
    res0.base.target = args0.target;
    res0.base.format = args0.format;
    res_size = args0.width * args0.height * util_format_get_blocksize(res0.base.format);
    res0.iovs = malloc(sizeof(struct iovec));
    res0.iovs[0].iov_base = malloc(res_size);
    res0.iovs[0].iov_len = res_size;
    res0.niovs = 1;
    memset(res0.iovs[0].iov_base, 0, res_size);
    virgl_renderer_resource_attach_iov(res0.handle, res0.iovs, res0.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res0.handle);

    memset(&surf0, 0, sizeof(surf0));
    surf0.base.format = args0.format;
    surf0.handle = 1;
    surf0.base.texture = &res0.base;
    virgl_encoder_create_surface(&ctx, surf0.handle, &res0, &surf0.base);

    /* 2. Create res1 (PIPE_FORMAT_R32G32B32A32_UINT, 4x4) */
    memset(&args1, 0, sizeof(args1));
    args1.handle = 2;
    args1.target = PIPE_TEXTURE_2D;
    args1.format = PIPE_FORMAT_R32G32B32A32_UINT;
    args1.bind = PIPE_BIND_RENDER_TARGET | PIPE_BIND_SAMPLER_VIEW;
    args1.width = 4;
    args1.height = 4;
    args1.depth = 1;
    args1.array_size = 1;
    ret = virgl_renderer_resource_create(&args1, NULL, 0);
    ck_assert_int_eq(ret, 0);
    res1.handle = args1.handle;
    res1.base.target = args1.target;
    res1.base.format = args1.format;
    res1.iovs = malloc(sizeof(struct iovec));
    res1.iovs[0].iov_base = malloc(res_size);
    res1.iovs[0].iov_len = res_size;
    res1.niovs = 1;
    memset(res1.iovs[0].iov_base, 0, res_size);
    virgl_renderer_resource_attach_iov(res1.handle, res1.iovs, res1.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res1.handle);

    memset(&surf1, 0, sizeof(surf1));
    surf1.base.format = args1.format;
    surf1.handle = 2;
    surf1.base.texture = &res1.base;
    virgl_encoder_create_surface(&ctx, surf1.handle, &res1, &surf1.base);

    /* 3. Bind both surfaces to the framebuffer */
    memset(&fb_state, 0, sizeof(fb_state));
    fb_state.nr_cbufs = 2;
    fb_state.zsbuf = NULL;
    fb_state.cbufs[0] = &surf0.base;
    fb_state.cbufs[1] = &surf1.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* 4. First clear both (PIPE_CLEAR_COLOR0 | PIPE_CLEAR_COLOR1) to {0, 0, 0, 0} */
    memset(&zero_color, 0, sizeof(zero_color));
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0 | PIPE_CLEAR_COLOR1, &zero_color, 0.0, 0);

    /* 5. Clear only PIPE_CLEAR_COLOR0 to {42, 7, 13, 99} */
    memset(&uint_color, 0, sizeof(uint_color));
    uint_color.ui[0] = 42;
    uint_color.ui[1] = 7;
    uint_color.ui[2] = 13;
    uint_color.ui[3] = 99;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &uint_color, 0.0, 0);

    /* 6. Readback both res0 and res1 */
    memset(&box, 0, sizeof(box));
    box.x = 0;
    box.y = 0;
    box.z = 0;
    box.width = 4;
    box.height = 4;
    box.depth = 1;
    virgl_encoder_transfer(&ctx, &res0, 0, 0, &box, 0, VIRGL_TRANSFER_FROM_HOST);
    virgl_encoder_transfer(&ctx, &res1, 0, 0, &box, 0, VIRGL_TRANSFER_FROM_HOST);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(1, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 1)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    uint32_t *ptr = res0.iovs[0].iov_base;
    ck_assert_uint_eq(ptr[0], 42);
    ck_assert_uint_eq(ptr[1], 7);
    ck_assert_uint_eq(ptr[2], 13);
    ck_assert_uint_eq(ptr[3], 99);

    uint32_t *ptr1 = (uint32_t *)res1.iovs[0].iov_base;
    ck_assert_uint_eq(ptr1[0], 0);
    ck_assert_uint_eq(ptr1[1], 0);
    ck_assert_uint_eq(ptr1[2], 0);
    ck_assert_uint_eq(ptr1[3], 0);

    /* Cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res0.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res1.handle);

    testvirgl_destroy_backed_res(&res0);
    testvirgl_destroy_backed_res(&res1);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_null_sampler_state_unbinds_previous_sampler)
{
    struct virgl_context ctx;
    struct virgl_resource cb_res, res_a, res_b, vbo;
    struct virgl_surface cbsurf;
    struct virgl_renderer_resource_create_args cb_args, args_a, args_b;
    struct pipe_framebuffer_state fb_state;
    struct pipe_vertex_element ve[1];
    struct pipe_vertex_buffer vbuf;
    struct pipe_sampler_view view_tmpl;
    struct virgl_sampler_view sv_a, sv_b;
    struct pipe_sampler_state s_state;
    struct pipe_draw_info info;
    struct virgl_box box;
    uint32_t handles[PIPE_SHADER_TYPES];
    int ve_handle, vs_handle, fs_a_handle, fs_b_handle;
    int blend_handle, dsa_handle, rs_handle;
    int s_handle;
    int ctx_handle = 1;
    uint32_t red_pixels[16];
    int ret;

    static const float draw_verts[3][4] = {
       { -1.0f, -1.0f, 0.0f, 1.0f },
       {  3.0f, -1.0f, 0.0f, 1.0f },
       { -1.0f,  3.0f, 0.0f, 1.0f },
    };

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* 1. Create color render target 50x50 B8G8R8A8_UNORM */
    memset(&cb_args, 0, sizeof(cb_args));
    cb_args.handle = ctx_handle++;
    cb_args.target = PIPE_TEXTURE_2D;
    cb_args.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    cb_args.bind = PIPE_BIND_RENDER_TARGET;
    cb_args.width = 50;
    cb_args.height = 50;
    cb_args.depth = 1;
    cb_args.array_size = 1;
    ret = virgl_renderer_resource_create(&cb_args, NULL, 0);
    ck_assert_int_eq(ret, 0);
    cb_res.handle = cb_args.handle;
    cb_res.base.target = cb_args.target;
    cb_res.base.format = cb_args.format;
    uint32_t cb_size = cb_args.width * cb_args.height * util_format_get_blocksize(cb_res.base.format);
    cb_res.iovs = malloc(sizeof(struct iovec));
    cb_res.iovs[0].iov_base = malloc(cb_size);
    cb_res.iovs[0].iov_len = cb_size;
    cb_res.niovs = 1;
    virgl_renderer_resource_attach_iov(cb_res.handle, cb_res.iovs, cb_res.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, cb_res.handle);

    memset(&cbsurf, 0, sizeof(cbsurf));
    cbsurf.base.format = cb_args.format;
    cbsurf.handle = ctx_handle++;
    cbsurf.base.texture = &cb_res.base;
    virgl_encoder_create_surface(&ctx, cbsurf.handle, &cb_res, &cbsurf.base);

    memset(&fb_state, 0, sizeof(fb_state));
    fb_state.nr_cbufs = 1;
    fb_state.cbufs[0] = &cbsurf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* 2. Create Texture A (PIPE_TEXTURE_2D, 4x4, B8G8R8A8_UNORM) filled with red (0xffff0000) */
    memset(&args_a, 0, sizeof(args_a));
    args_a.handle = ctx_handle++;
    args_a.target = PIPE_TEXTURE_2D;
    args_a.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    args_a.bind = PIPE_BIND_SAMPLER_VIEW;
    args_a.width = 4;
    args_a.height = 4;
    args_a.depth = 1;
    args_a.array_size = 1;
    ret = virgl_renderer_resource_create(&args_a, NULL, 0);
    ck_assert_int_eq(ret, 0);
    res_a.handle = args_a.handle;
    res_a.base.target = args_a.target;
    res_a.base.format = args_a.format;
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res_a.handle);

    for (int i = 0; i < 16; i++)
       red_pixels[i] = 0xffff0000;

    memset(&box, 0, sizeof(box));
    box.w = 4;
    box.h = 4;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &res_a, 0, 0, (struct pipe_box *)&box, red_pixels, 4 * sizeof(uint32_t), 0);

    memset(&view_tmpl, 0, sizeof(view_tmpl));
    view_tmpl.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    view_tmpl.swizzle_r = PIPE_SWIZZLE_X;
    view_tmpl.swizzle_g = PIPE_SWIZZLE_Y;
    view_tmpl.swizzle_b = PIPE_SWIZZLE_Z;
    view_tmpl.swizzle_a = PIPE_SWIZZLE_W;

    sv_a.handle = ctx_handle++;
    virgl_encode_sampler_view(&ctx, sv_a.handle, &res_a, &view_tmpl);

    /* 3. Create Sampler State S with min_mip_filter = PIPE_TEX_MIPFILTER_LINEAR and CLAMP_TO_BORDER */
    memset(&s_state, 0, sizeof(s_state));
    s_state.min_img_filter = PIPE_TEX_FILTER_NEAREST;
    s_state.mag_img_filter = PIPE_TEX_FILTER_NEAREST;
    s_state.min_mip_filter = PIPE_TEX_MIPFILTER_LINEAR;
    s_state.wrap_s = PIPE_TEX_WRAP_CLAMP_TO_BORDER;
    s_state.wrap_t = PIPE_TEX_WRAP_CLAMP_TO_BORDER;
    s_state.wrap_r = PIPE_TEX_WRAP_CLAMP_TO_BORDER;
    s_state.border_color.f[0] = 0.0f;
    s_state.border_color.f[1] = 0.0f;
    s_state.border_color.f[2] = 0.0f;
    s_state.border_color.f[3] = 1.0f;

    s_handle = ctx_handle++;
    virgl_encode_sampler_state(&ctx, s_handle, &s_state);

    /* 4. Create Texture B (PIPE_TEXTURE_2D, 4x4, B8G8R8A8_UNORM) filled with green (0xff00ff00) */
    memset(&args_b, 0, sizeof(args_b));
    args_b.handle = ctx_handle++;
    args_b.target = PIPE_TEXTURE_2D;
    args_b.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    args_b.bind = PIPE_BIND_SAMPLER_VIEW;
    args_b.width = 4;
    args_b.height = 4;
    args_b.depth = 1;
    args_b.array_size = 1;
    ret = virgl_renderer_resource_create(&args_b, NULL, 0);
    ck_assert_int_eq(ret, 0);
    res_b.handle = args_b.handle;
    res_b.base.target = args_b.target;
    res_b.base.format = args_b.format;
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, res_b.handle);

    for (int i = 0; i < 16; i++)
       red_pixels[i] = 0xff00ff00; /* reuse red_pixels buffer for green */

    memset(&box, 0, sizeof(box));
    box.w = 4;
    box.h = 4;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &res_b, 0, 0, (struct pipe_box *)&box, red_pixels, 4 * sizeof(uint32_t), 0);

    memset(&view_tmpl, 0, sizeof(view_tmpl));
    view_tmpl.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    view_tmpl.swizzle_r = PIPE_SWIZZLE_X;
    view_tmpl.swizzle_g = PIPE_SWIZZLE_Y;
    view_tmpl.swizzle_b = PIPE_SWIZZLE_Z;
    view_tmpl.swizzle_a = PIPE_SWIZZLE_W;

    sv_b.handle = ctx_handle++;
    virgl_encode_sampler_view(&ctx, sv_b.handle, &res_b, &view_tmpl);

    /* 5. Pipeline State (VBO, vertex elements, blend, DSA, rasterizer, viewport) */
    ve_handle = ctx_handle++;
    memset(ve, 0, sizeof(ve));
    ve[0].src_offset = 0;
    ve[0].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    virgl_encoder_create_vertex_elements(&ctx, ve_handle, 1, ve);
    virgl_encode_bind_object(&ctx, ve_handle, VIRGL_OBJECT_VERTEX_ELEMENTS);

    ret = testvirgl_create_backed_simple_buffer(&vbo, ctx_handle++, sizeof(draw_verts), PIPE_BIND_VERTEX_BUFFER);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

    memset(&box, 0, sizeof(box));
    box.w = sizeof(draw_verts);
    box.h = 1;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, draw_verts, box.w, 0);

    memset(&vbuf, 0, sizeof(vbuf));
    vbuf.stride = 4 * sizeof(float);
    vbuf.buffer_offset = 0;
    vbuf.buffer = &vbo.base;
    virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

    blend_handle = ctx_handle++;
    struct pipe_blend_state blend;
    memset(&blend, 0, sizeof(blend));
    blend.rt[0].colormask = PIPE_MASK_RGBA;
    virgl_encode_blend_state(&ctx, blend_handle, &blend);
    virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);

    dsa_handle = ctx_handle++;
    struct pipe_depth_stencil_alpha_state dsa;
    memset(&dsa, 0, sizeof(dsa));
    virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
    virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);

    rs_handle = ctx_handle++;
    struct pipe_rasterizer_state rasterizer;
    memset(&rasterizer, 0, sizeof(rasterizer));
    rasterizer.cull_face = PIPE_FACE_NONE;
    rasterizer.half_pixel_center = 1;
    rasterizer.bottom_edge_rule = 1;
    rasterizer.depth_clip = 1;
    virgl_encode_rasterizer_state(&ctx, rs_handle, &rasterizer);
    virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);

    struct pipe_viewport_state vp;
    memset(&vp, 0, sizeof(vp));
    vp.scale[0] = 25.0f;
    vp.scale[1] = 25.0f;
    vp.scale[2] = 0.5f;
    vp.translate[0] = 25.0f;
    vp.translate[1] = 25.0f;
    vp.translate[2] = 0.5f;
    virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);

    /* 6. Shaders */
    struct pipe_shader_state vs;
    const char *vs_text =
       "VERT\n"
       "DCL IN[0]\n"
       "DCL OUT[0], POSITION\n"
       "  0: MOV OUT[0], IN[0]\n"
       "  1: END\n";
    memset(&vs, 0, sizeof(vs));
    vs_handle = ctx_handle++;
    virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX, &vs, vs_text);
    virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);

    struct pipe_shader_state fs_a;
    const char *fs_a_text =
       "FRAG\n"
       "DCL SVIEW[0], 2D, FLOAT\n"
       "DCL SAMP[0]\n"
       "DCL OUT[0], COLOR\n"
       "IMM[0] FLT32 { 0.5, 0.5, 0.0, 1.0 }\n"
       "  0: TEX OUT[0], IMM[0], SAMP[0], 2D\n"
       "  1: END\n";
    memset(&fs_a, 0, sizeof(fs_a));
    fs_a_handle = ctx_handle++;
    virgl_encode_shader_state(&ctx, fs_a_handle, PIPE_SHADER_FRAGMENT, &fs_a, fs_a_text);

    struct pipe_shader_state fs_b;
    const char *fs_b_text =
       "FRAG\n"
       "DCL SVIEW[0], 2D, FLOAT\n"
       "DCL SAMP[0]\n"
       "DCL OUT[0], COLOR\n"
       "IMM[0] FLT32 { 1.5, 0.5, 0.0, 1.0 }\n"
       "  0: TEX OUT[0], IMM[0], SAMP[0], 2D\n"
       "  1: END\n";
    memset(&fs_b, 0, sizeof(fs_b));
    fs_b_handle = ctx_handle++;
    virgl_encode_shader_state(&ctx, fs_b_handle, PIPE_SHADER_FRAGMENT, &fs_b, fs_b_text);

    /* 7. Draw 1: Bind sv_a, bind sampler state [s_handle], link fs_a, and draw */
    struct virgl_sampler_view *views_a[1] = { &sv_a };
    virgl_encode_set_sampler_views(&ctx, PIPE_SHADER_FRAGMENT, 0, 1, views_a);

    uint32_t samp_handles_a[1] = { s_handle };
    virgl_encode_bind_sampler_states(&ctx, PIPE_SHADER_FRAGMENT, 0, 1, samp_handles_a);

    virgl_encode_bind_shader(&ctx, fs_a_handle, PIPE_SHADER_FRAGMENT);
    memset(handles, 0, sizeof(handles));
    handles[PIPE_SHADER_VERTEX] = vs_handle;
    handles[PIPE_SHADER_FRAGMENT] = fs_a_handle;
    virgl_encode_link_shader(&ctx, handles);

    memset(&info, 0, sizeof(info));
    info.count = 3;
    info.mode = PIPE_PRIM_TRIANGLES;
    virgl_encoder_draw_vbo(&ctx, &info);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(1, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 1)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    memset(&box, 0, sizeof(box));
    box.w = 1;
    box.h = 1;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(cb_res.handle, ctx.ctx_id, 0, 200, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    /* 8. Draw 2: Bind sv_b, bind NULL sampler state [0], link fs_b, and draw */
    struct virgl_sampler_view *views_b[1] = { &sv_b };
    virgl_encode_set_sampler_views(&ctx, PIPE_SHADER_FRAGMENT, 0, 1, views_b);

    uint32_t samp_handles_b[1] = { 0 };
    virgl_encode_bind_sampler_states(&ctx, PIPE_SHADER_FRAGMENT, 0, 1, samp_handles_b);

    virgl_encode_bind_shader(&ctx, fs_b_handle, PIPE_SHADER_FRAGMENT);
    handles[PIPE_SHADER_FRAGMENT] = fs_b_handle;
    virgl_encode_link_shader(&ctx, handles);

    virgl_encoder_draw_vbo(&ctx, &info);

    /* 9. Send cmdbuf and wait for fence */
    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(1, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 1)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    /* 10. Read back pixel (0, 0) and assert green (0xff00ff00) */
    memset(&box, 0, sizeof(box));
    box.w = 1;
    box.h = 1;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(cb_res.handle, ctx.ctx_id, 0, 200, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    uint32_t *ptr = cb_res.iovs[0].iov_base;
    ck_assert_uint_eq(ptr[0], 0xff00ff00);

    /* Cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, cb_res.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res_a.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, res_b.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, vbo.handle);

    testvirgl_destroy_backed_res(&vbo);
    virgl_renderer_resource_unref(res_a.handle);
    virgl_renderer_resource_unref(res_b.handle);
    testvirgl_destroy_backed_res(&cb_res);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_partial_constant_buffer_upload)
{
    struct virgl_context ctx;
    struct virgl_resource cb_res, vbo;
    struct virgl_surface cbsurf;
    struct virgl_renderer_resource_create_args cb_args;
    struct pipe_framebuffer_state fb_state;
    struct pipe_vertex_element ve[1];
    struct pipe_vertex_buffer vbuf;
    struct pipe_draw_info info;
    struct virgl_box box;
    uint32_t handles[PIPE_SHADER_TYPES];
    int ve_handle, vs_handle, fs_handle;
    int blend_handle, dsa_handle, rs_handle;
    int ctx_handle = 1;
    int ret;

    static const float draw_verts[3][4] = {
       { -1.0f, -1.0f, 0.0f, 1.0f },
       {  3.0f, -1.0f, 0.0f, 1.0f },
       { -1.0f,  3.0f, 0.0f, 1.0f },
    };

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* 1. Create color render target 50x50 B8G8R8A8_UNORM */
    memset(&cb_args, 0, sizeof(cb_args));
    cb_args.handle = ctx_handle++;
    cb_args.target = PIPE_TEXTURE_2D;
    cb_args.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    cb_args.bind = PIPE_BIND_RENDER_TARGET;
    cb_args.width = 50;
    cb_args.height = 50;
    cb_args.depth = 1;
    cb_args.array_size = 1;
    ret = virgl_renderer_resource_create(&cb_args, NULL, 0);
    ck_assert_int_eq(ret, 0);
    cb_res.handle = cb_args.handle;
    cb_res.base.target = cb_args.target;
    cb_res.base.format = cb_args.format;
    uint32_t cb_size = cb_args.width * cb_args.height * util_format_get_blocksize(cb_res.base.format);
    cb_res.iovs = malloc(sizeof(struct iovec));
    cb_res.iovs[0].iov_base = malloc(cb_size);
    cb_res.iovs[0].iov_len = cb_size;
    cb_res.niovs = 1;
    virgl_renderer_resource_attach_iov(cb_res.handle, cb_res.iovs, cb_res.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, cb_res.handle);

    memset(&cbsurf, 0, sizeof(cbsurf));
    cbsurf.base.format = cb_args.format;
    cbsurf.handle = ctx_handle++;
    cbsurf.base.texture = &cb_res.base;
    virgl_encoder_create_surface(&ctx, cbsurf.handle, &cb_res, &cbsurf.base);

    memset(&fb_state, 0, sizeof(fb_state));
    fb_state.nr_cbufs = 1;
    fb_state.cbufs[0] = &cbsurf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* 2. Pipeline State (VBO, vertex elements, blend, DSA, rasterizer, viewport) */
    ve_handle = ctx_handle++;
    memset(ve, 0, sizeof(ve));
    ve[0].src_offset = 0;
    ve[0].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    virgl_encoder_create_vertex_elements(&ctx, ve_handle, 1, ve);
    virgl_encode_bind_object(&ctx, ve_handle, VIRGL_OBJECT_VERTEX_ELEMENTS);

    ret = testvirgl_create_backed_simple_buffer(&vbo, ctx_handle++, sizeof(draw_verts), PIPE_BIND_VERTEX_BUFFER);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

    memset(&box, 0, sizeof(box));
    box.w = sizeof(draw_verts);
    box.h = 1;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, draw_verts, box.w, 0);

    memset(&vbuf, 0, sizeof(vbuf));
    vbuf.stride = 4 * sizeof(float);
    vbuf.buffer_offset = 0;
    vbuf.buffer = &vbo.base;
    virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

    blend_handle = ctx_handle++;
    struct pipe_blend_state blend;
    memset(&blend, 0, sizeof(blend));
    blend.rt[0].colormask = PIPE_MASK_RGBA;
    virgl_encode_blend_state(&ctx, blend_handle, &blend);
    virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);

    dsa_handle = ctx_handle++;
    struct pipe_depth_stencil_alpha_state dsa;
    memset(&dsa, 0, sizeof(dsa));
    virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
    virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);

    rs_handle = ctx_handle++;
    struct pipe_rasterizer_state rasterizer;
    memset(&rasterizer, 0, sizeof(rasterizer));
    rasterizer.cull_face = PIPE_FACE_NONE;
    rasterizer.half_pixel_center = 1;
    rasterizer.bottom_edge_rule = 1;
    rasterizer.depth_clip = 1;
    virgl_encode_rasterizer_state(&ctx, rs_handle, &rasterizer);
    virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);

    struct pipe_viewport_state vp;
    memset(&vp, 0, sizeof(vp));
    vp.scale[0] = 25.0f;
    vp.scale[1] = 25.0f;
    vp.scale[2] = 0.5f;
    vp.translate[0] = 25.0f;
    vp.translate[1] = 25.0f;
    vp.translate[2] = 0.5f;
    virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);

    /* 4. Create Vertex and Fragment Shaders */
    struct pipe_shader_state vs;
    const char *vs_text =
       "VERT\n"
       "DCL IN[0]\n"
       "DCL OUT[0], POSITION\n"
       "  0: MOV OUT[0], IN[0]\n"
       "  1: END\n";
    memset(&vs, 0, sizeof(vs));
    vs_handle = ctx_handle++;
    virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX, &vs, vs_text);
    virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);

    struct pipe_shader_state fs;
    const char *fs_text =
       "FRAG\n"
       "DCL CONST[0..3]\n"
       "DCL OUT[0], COLOR\n"
       "IMM[0] FLT32 { 0.0, 0.0, 0.0, 0.0 }\n"
       "  0: MAD OUT[0], CONST[3], IMM[0].xxxx, CONST[0]\n"
       "  1: END\n";
    memset(&fs, 0, sizeof(fs));
    fs_handle = ctx_handle++;
    virgl_encode_shader_state(&ctx, fs_handle, PIPE_SHADER_FRAGMENT, &fs, fs_text);
    virgl_encode_bind_shader(&ctx, fs_handle, PIPE_SHADER_FRAGMENT);

    memset(handles, 0, sizeof(handles));
    handles[PIPE_SHADER_VERTEX] = vs_handle;
    handles[PIPE_SHADER_FRAGMENT] = fs_handle;
    virgl_encode_link_shader(&ctx, handles);

    /* 5. Draw 1: 4-float constant buffer {1.0f, 1.0f, 1.0f, 1.0f} */
    float const1[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    virgl_encoder_write_constant_buffer(&ctx, PIPE_SHADER_FRAGMENT, 0, 4, const1);

    memset(&info, 0, sizeof(info));
    info.count = 3;
    info.mode = PIPE_PRIM_TRIANGLES;
    virgl_encoder_draw_vbo(&ctx, &info);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(1, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 1)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    /* 6. Draw 2: Partial 2-float constant buffer {0.0f, 1.0f} */
    float const2[2] = { 0.0f, 1.0f };
    virgl_encoder_write_constant_buffer(&ctx, PIPE_SHADER_FRAGMENT, 0, 2, const2);

    virgl_encoder_draw_vbo(&ctx, &info);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(2, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 2)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    /* 7. Read back pixel (0, 0) and assert green with zero B/A: 0x0000ff00 */
    memset(&box, 0, sizeof(box));
    box.w = 1;
    box.h = 1;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(cb_res.handle, ctx.ctx_id, 0, 200, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);

    uint32_t *ptr = cb_res.iovs[0].iov_base;
    ck_assert_uint_eq(ptr[0], 0x0000ff00);

    /* Cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, cb_res.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, vbo.handle);

    testvirgl_destroy_backed_res(&vbo);
    testvirgl_destroy_backed_res(&cb_res);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_tbo_mid_frame_transfer_update)
{
    struct virgl_context ctx;
    struct virgl_renderer_resource_create_args cb_args;
    struct virgl_resource cb_res;
    struct virgl_surface cbsurf;
    struct pipe_framebuffer_state fb_state;
    struct virgl_renderer_resource_create_args tbo_args;
    struct virgl_resource tbo_res;
    struct pipe_sampler_view view_tmpl;
    struct virgl_sampler_view sv;
    struct pipe_vertex_element ve[1];
    struct virgl_resource vbo;
    struct pipe_vertex_buffer vbuf;
    struct pipe_box box;
    struct pipe_draw_info info;
    uint32_t ctx_handle = 1;
    uint32_t sv_handle, s_handle, ve_handle, blend_handle, dsa_handle, rs_handle;
    uint32_t vs_handle, fs_handle;
    uint32_t handles[PIPE_SHADER_TYPES];
    int ret;

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* Initialize capabilities (including max_texture_buffer_size) */
    uint32_t max_ver, max_size;
    virgl_renderer_get_cap_set(1, &max_ver, &max_size);
    union virgl_caps caps;
    virgl_renderer_fill_caps(1, 1, &caps);

    /* 1. Create color render target 50x50 B8G8R8A8_UNORM */
    memset(&cb_args, 0, sizeof(cb_args));
    cb_args.handle = ctx_handle++;
    cb_args.target = PIPE_TEXTURE_2D;
    cb_args.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    cb_args.bind = PIPE_BIND_RENDER_TARGET;
    cb_args.width = 50;
    cb_args.height = 50;
    cb_args.depth = 1;
    cb_args.array_size = 1;
    ret = virgl_renderer_resource_create(&cb_args, NULL, 0);
    ck_assert_int_eq(ret, 0);
    cb_res.handle = cb_args.handle;
    cb_res.base.target = cb_args.target;
    cb_res.base.format = cb_args.format;
    uint32_t cb_size = cb_args.width * cb_args.height * util_format_get_blocksize(cb_res.base.format);
    cb_res.iovs = malloc(sizeof(struct iovec));
    cb_res.iovs[0].iov_base = malloc(cb_size);
    cb_res.iovs[0].iov_len = cb_size;
    cb_res.niovs = 1;
    virgl_renderer_resource_attach_iov(cb_res.handle, cb_res.iovs, cb_res.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, cb_res.handle);

    memset(&cbsurf, 0, sizeof(cbsurf));
    cbsurf.base.format = cb_args.format;
    cbsurf.handle = ctx_handle++;
    cbsurf.base.texture = &cb_res.base;
    virgl_encoder_create_surface(&ctx, cbsurf.handle, &cb_res, &cbsurf.base);

    memset(&fb_state, 0, sizeof(fb_state));
    fb_state.nr_cbufs = 1;
    fb_state.cbufs[0] = &cbsurf.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    /* 2. Create TBO resource (PIPE_BUFFER, size = 16, PIPE_BIND_SAMPLER_VIEW) */
    memset(&tbo_args, 0, sizeof(tbo_args));
    tbo_args.handle = ctx_handle++;
    tbo_args.target = PIPE_BUFFER;
    tbo_args.format = PIPE_FORMAT_R8_UNORM;
    tbo_args.bind = PIPE_BIND_SAMPLER_VIEW;
    tbo_args.width = 16;
    tbo_args.height = 1;
    tbo_args.depth = 1;
    tbo_args.array_size = 1;
    ret = virgl_renderer_resource_create(&tbo_args, NULL, 0);
    ck_assert_int_eq(ret, 0);
    tbo_res.handle = tbo_args.handle;
    tbo_res.base.target = tbo_args.target;
    tbo_res.base.format = tbo_args.format;
    tbo_res.iovs = malloc(sizeof(struct iovec));
    tbo_res.iovs[0].iov_base = malloc(16);
    tbo_res.iovs[0].iov_len = 16;
    tbo_res.niovs = 1;
    virgl_renderer_resource_attach_iov(tbo_res.handle, tbo_res.iovs, tbo_res.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, tbo_res.handle);

    /* 3. Create Sampler View over TBO with PIPE_FORMAT_R32G32B32A32_FLOAT */
    memset(&view_tmpl, 0, sizeof(view_tmpl));
    view_tmpl.format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    view_tmpl.swizzle_r = PIPE_SWIZZLE_X;
    view_tmpl.swizzle_g = PIPE_SWIZZLE_Y;
    view_tmpl.swizzle_b = PIPE_SWIZZLE_Z;
    view_tmpl.swizzle_a = PIPE_SWIZZLE_W;
    view_tmpl.u.buf.first_element = 0;
    view_tmpl.u.buf.last_element = 0;

    sv_handle = ctx_handle++;
    sv.handle = sv_handle;
    virgl_encode_sampler_view(&ctx, sv.handle, &tbo_res, &view_tmpl);

    /* 4. Sampler State */
    struct pipe_sampler_state s_state;
    memset(&s_state, 0, sizeof(s_state));
    s_handle = ctx_handle++;
    virgl_encode_sampler_state(&ctx, s_handle, &s_state);

    /* 5. Shaders: VS passes vertex position; FS fetches texel 0 from TBO via TXF */
    struct pipe_shader_state vs;
    const char *vs_text =
       "VERT\n"
       "DCL IN[0]\n"
       "DCL OUT[0], POSITION\n"
       "  0: MOV OUT[0], IN[0]\n"
       "  1: END\n";
    memset(&vs, 0, sizeof(vs));
    vs_handle = ctx_handle++;
    virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX, &vs, vs_text);
    virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);

    struct pipe_shader_state fs;
    const char *fs_text =
       "FRAG\n"
       "DCL SVIEW[0], BUFFER, FLOAT\n"
       "DCL SAMP[0]\n"
       "DCL OUT[0], COLOR\n"
       "IMM[0] INT32 { 0, 0, 0, 0 }\n"
       "  0: TXF OUT[0], IMM[0], SAMP[0], BUFFER\n"
       "  1: END\n";
    memset(&fs, 0, sizeof(fs));
    fs_handle = ctx_handle++;
    virgl_encode_shader_state(&ctx, fs_handle, PIPE_SHADER_FRAGMENT, &fs, fs_text);
    virgl_encode_bind_shader(&ctx, fs_handle, PIPE_SHADER_FRAGMENT);

    memset(handles, 0, sizeof(handles));
    handles[PIPE_SHADER_VERTEX] = vs_handle;
    handles[PIPE_SHADER_FRAGMENT] = fs_handle;
    virgl_encode_link_shader(&ctx, handles);

    struct virgl_sampler_view *views[1] = { &sv };
    virgl_encode_set_sampler_views(&ctx, PIPE_SHADER_FRAGMENT, 0, 1, views);
    uint32_t samp_handles[1] = { s_handle };
    virgl_encode_bind_sampler_states(&ctx, PIPE_SHADER_FRAGMENT, 0, 1, samp_handles);

    /* 6. Pipeline state (VBO, vertex elements, blend, DSA, rasterizer, viewport) */
    ve_handle = ctx_handle++;
    memset(ve, 0, sizeof(ve));
    ve[0].src_offset = 0;
    ve[0].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    virgl_encoder_create_vertex_elements(&ctx, ve_handle, 1, ve);
    virgl_encode_bind_object(&ctx, ve_handle, VIRGL_OBJECT_VERTEX_ELEMENTS);

    /* Vertices for left half ([-1, 0] in x) and right half ([0, 1] in x) */
    float draw_verts[12 * 4] = {
       /* Left quad: 6 vertices */
       -1.0f, -1.0f, 0.0f, 1.0f,
        0.0f, -1.0f, 0.0f, 1.0f,
        0.0f,  1.0f, 0.0f, 1.0f,
       -1.0f, -1.0f, 0.0f, 1.0f,
        0.0f,  1.0f, 0.0f, 1.0f,
       -1.0f,  1.0f, 0.0f, 1.0f,
       /* Right quad: 6 vertices */
        0.0f, -1.0f, 0.0f, 1.0f,
        1.0f, -1.0f, 0.0f, 1.0f,
        1.0f,  1.0f, 0.0f, 1.0f,
        0.0f, -1.0f, 0.0f, 1.0f,
        1.0f,  1.0f, 0.0f, 1.0f,
        0.0f,  1.0f, 0.0f, 1.0f,
    };
    ret = testvirgl_create_backed_simple_buffer(&vbo, ctx_handle++, sizeof(draw_verts), PIPE_BIND_VERTEX_BUFFER);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

    memset(&box, 0, sizeof(box));
    box.width = sizeof(draw_verts);
    box.height = 1;
    box.depth = 1;
    virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, draw_verts, box.width, 0);

    memset(&vbuf, 0, sizeof(vbuf));
    vbuf.stride = 4 * sizeof(float);
    vbuf.buffer_offset = 0;
    vbuf.buffer = &vbo.base;
    virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

    blend_handle = ctx_handle++;
    struct pipe_blend_state blend;
    memset(&blend, 0, sizeof(blend));
    blend.rt[0].colormask = PIPE_MASK_RGBA;
    virgl_encode_blend_state(&ctx, blend_handle, &blend);
    virgl_encode_bind_object(&ctx, blend_handle, VIRGL_OBJECT_BLEND);

    dsa_handle = ctx_handle++;
    struct pipe_depth_stencil_alpha_state dsa;
    memset(&dsa, 0, sizeof(dsa));
    virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
    virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);

    rs_handle = ctx_handle++;
    struct pipe_rasterizer_state rasterizer;
    memset(&rasterizer, 0, sizeof(rasterizer));
    rasterizer.cull_face = PIPE_FACE_NONE;
    rasterizer.half_pixel_center = 1;
    rasterizer.bottom_edge_rule = 1;
    rasterizer.depth_clip = 1;
    virgl_encode_rasterizer_state(&ctx, rs_handle, &rasterizer);
    virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);

    struct pipe_viewport_state vp;
    memset(&vp, 0, sizeof(vp));
    vp.scale[0] = 25.0f;
    vp.scale[1] = 25.0f;
    vp.scale[2] = 0.5f;
    vp.translate[0] = 25.0f;
    vp.translate[1] = 25.0f;
    vp.translate[2] = 0.5f;
    virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);

    /* Clear framebuffer to black */
    union pipe_color_union clear_color = { .f = { 0.0f, 0.0f, 0.0f, 1.0f } };
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &clear_color, 0, 0);

    /* 7. Upload green {0.0f, 1.0f, 0.0f, 1.0f} to TBO offset 0 via inline write */
    float green_color[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    struct virgl_box tbo_box = { .x = 0, .y = 0, .z = 0, .w = 16, .h = 1, .d = 1 };
    virgl_encoder_inline_write(&ctx, &tbo_res, 0, PIPE_TRANSFER_WRITE,
                               (const struct pipe_box *)&tbo_box, green_color, 0, 0);

    /* Encode Draw 1 (left half: vertices 0..6) */
    memset(&info, 0, sizeof(info));
    info.start = 0;
    info.count = 6;
    info.mode = PIPE_PRIM_TRIANGLES;
    virgl_encoder_draw_vbo(&ctx, &info);

    /* Overwrite TBO offset 0 in-stream with blue {0.0f, 0.0f, 1.0f, 1.0f} */
    float blue_color[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    virgl_encoder_inline_write(&ctx, &tbo_res, 0, PIPE_TRANSFER_WRITE,
                               (const struct pipe_box *)&tbo_box, blue_color, 0, 0);

    /* Encode Draw 2 (right half: vertices 6..12) */
    info.start = 6;
    info.count = 6;
    virgl_encoder_draw_vbo(&ctx, &info);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    /* Wait for completion via fence */
    testvirgl_reset_fence();
    virgl_renderer_create_fence(1, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 1)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    /* 8. Read back render target */
    uint32_t pixels[50 * 50] = { 0 };
    struct virgl_box read_box = { .x = 0, .y = 0, .z = 0, .w = 50, .h = 50, .d = 1 };
    struct iovec read_iov = { .iov_base = pixels, .iov_len = sizeof(pixels) };
    ret = virgl_renderer_transfer_read_iov(cb_res.handle, ctx.ctx_id, 0, 50 * sizeof(uint32_t), 0, &read_box, 0, &read_iov, 1);
    ck_assert_int_eq(ret, 0);

    /* Pixel (10, 25) must be green (0xff00ff00), pixel (40, 25) must be blue (0xff0000ff) */
    uint32_t pixel_left = pixels[25 * 50 + 10];
    uint32_t pixel_right = pixels[25 * 50 + 40];
    ck_assert_msg(pixel_left == 0xff00ff00, "Expected left pixel to be green (0xff00ff00), got 0x%08x", pixel_left);
    ck_assert_msg(pixel_right == 0xff0000ff, "Expected right pixel to be blue (0xff0000ff), got 0x%08x", pixel_right);

    free(cb_res.iovs[0].iov_base);
    free(cb_res.iovs);
    free(tbo_res.iovs[0].iov_base);
    free(tbo_res.iovs);
    testvirgl_destroy_backed_res(&vbo);
    virgl_renderer_resource_unref(tbo_res.handle);
    virgl_renderer_resource_unref(cb_res.handle);
    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

START_TEST(virgl_test_dual_src_blend_and_mrt_switch)
{
    struct virgl_context ctx;
    struct virgl_resource cb_res0, cb_res1;
    struct virgl_surface cbsurf0, cbsurf1;
    struct virgl_renderer_resource_create_args cb_args0, cb_args1;
    struct pipe_framebuffer_state fb_state;
    struct virgl_resource vbo;
    struct pipe_vertex_element ve[1];
    struct pipe_vertex_buffer vbuf;
    int ve_handle, vs_handle, fs_handle;
    int ds_blend_handle, mrt_blend_handle, dsa_handle, rs_handle;
    int ctx_handle = 1;
    union pipe_color_union red_color, black_color;
    struct virgl_box box;
    uint32_t handles[PIPE_SHADER_TYPES];
    int ret;

    static const float draw_verts[3][4] = {
       { -1.0f, -1.0f, 0.0f, 1.0f },
       {  3.0f, -1.0f, 0.0f, 1.0f },
       { -1.0f,  3.0f, 0.0f, 1.0f },
    };

    ret = testvirgl_init_ctx_cmdbuf(&ctx, context_flags);
    ck_assert_int_eq(ret, 0);

    /* 1. Create cbuf0 (PIPE_FORMAT_B8G8R8A8_UNORM, 50x50) */
    memset(&cb_args0, 0, sizeof(cb_args0));
    cb_args0.handle = 1;
    cb_args0.target = PIPE_TEXTURE_2D;
    cb_args0.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    cb_args0.bind = PIPE_BIND_RENDER_TARGET | PIPE_BIND_SAMPLER_VIEW;
    cb_args0.width = 50;
    cb_args0.height = 50;
    cb_args0.depth = 1;
    cb_args0.array_size = 1;
    ret = virgl_renderer_resource_create(&cb_args0, NULL, 0);
    ck_assert_int_eq(ret, 0);
    cb_res0.handle = cb_args0.handle;
    cb_res0.base.target = cb_args0.target;
    cb_res0.base.format = cb_args0.format;
    uint32_t cb_size = cb_args0.width * cb_args0.height * util_format_get_blocksize(cb_res0.base.format);
    cb_res0.iovs = malloc(sizeof(struct iovec));
    cb_res0.iovs[0].iov_base = malloc(cb_size);
    cb_res0.iovs[0].iov_len = cb_size;
    cb_res0.niovs = 1;
    virgl_renderer_resource_attach_iov(cb_res0.handle, cb_res0.iovs, cb_res0.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, cb_res0.handle);

    memset(&cbsurf0, 0, sizeof(cbsurf0));
    cbsurf0.base.format = cb_args0.format;
    cbsurf0.handle = ctx_handle++;
    cbsurf0.base.texture = &cb_res0.base;
    virgl_encoder_create_surface(&ctx, cbsurf0.handle, &cb_res0, &cbsurf0.base);

    /* 2. Create cbuf1 (PIPE_FORMAT_B8G8R8A8_UNORM, 50x50) */
    memset(&cb_args1, 0, sizeof(cb_args1));
    cb_args1.handle = 2;
    cb_args1.target = PIPE_TEXTURE_2D;
    cb_args1.format = PIPE_FORMAT_B8G8R8A8_UNORM;
    cb_args1.bind = PIPE_BIND_RENDER_TARGET | PIPE_BIND_SAMPLER_VIEW;
    cb_args1.width = 50;
    cb_args1.height = 50;
    cb_args1.depth = 1;
    cb_args1.array_size = 1;
    ret = virgl_renderer_resource_create(&cb_args1, NULL, 0);
    ck_assert_int_eq(ret, 0);
    cb_res1.handle = cb_args1.handle;
    cb_res1.base.target = cb_args1.target;
    cb_res1.base.format = cb_args1.format;
    cb_res1.iovs = malloc(sizeof(struct iovec));
    cb_res1.iovs[0].iov_base = malloc(cb_size);
    cb_res1.iovs[0].iov_len = cb_size;
    cb_res1.niovs = 1;
    virgl_renderer_resource_attach_iov(cb_res1.handle, cb_res1.iovs, cb_res1.niovs);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, cb_res1.handle);

    memset(&cbsurf1, 0, sizeof(cbsurf1));
    cbsurf1.base.format = cb_args1.format;
    cbsurf1.handle = ctx_handle++;
    cbsurf1.base.texture = &cb_res1.base;
    virgl_encoder_create_surface(&ctx, cbsurf1.handle, &cb_res1, &cbsurf1.base);

    /* 3. Set up vertex buffer and elements */
    ve_handle = ctx_handle++;
    memset(ve, 0, sizeof(ve));
    ve[0].src_offset = 0;
    ve[0].src_format = PIPE_FORMAT_R32G32B32A32_FLOAT;
    virgl_encoder_create_vertex_elements(&ctx, ve_handle, 1, ve);
    virgl_encode_bind_object(&ctx, ve_handle, VIRGL_OBJECT_VERTEX_ELEMENTS);

    ret = testvirgl_create_backed_simple_buffer(&vbo, 3, sizeof(draw_verts), PIPE_BIND_VERTEX_BUFFER);
    ck_assert_int_eq(ret, 0);
    virgl_renderer_ctx_attach_resource(ctx.ctx_id, vbo.handle);

    memset(&box, 0, sizeof(box));
    box.w = sizeof(draw_verts);
    box.h = 1;
    box.d = 1;
    virgl_encoder_inline_write(&ctx, &vbo, 0, 0, (struct pipe_box *)&box, draw_verts, box.w, 0);

    memset(&vbuf, 0, sizeof(vbuf));
    vbuf.stride = 4 * sizeof(float);
    vbuf.buffer_offset = 0;
    vbuf.buffer = &vbo.base;
    virgl_encoder_set_vertex_buffers(&ctx, 1, &vbuf);

    /* 4. Shaders */
    {
       struct pipe_shader_state vs;
       const char *vs_text =
          "VERT\n"
          "PROPERTY SEPARABLE_PROGRAM 1\n"
          "DCL IN[0]\n"
          "DCL OUT[0], POSITION\n"
          "  0: MOV OUT[0], IN[0]\n"
          "  1: END\n";
       memset(&vs, 0, sizeof(vs));
       vs_handle = ctx_handle++;
       virgl_encode_shader_state(&ctx, vs_handle, PIPE_SHADER_VERTEX, &vs, vs_text);
       virgl_encode_bind_shader(&ctx, vs_handle, PIPE_SHADER_VERTEX);
    }
    {
       struct pipe_shader_state fs;
       const char *fs_text =
          "FRAG\n"
          "PROPERTY SEPARABLE_PROGRAM 1\n"
          "DCL OUT[0], COLOR\n"
          "DCL OUT[1], COLOR[1]\n"
          "IMM[0] FLT32 { 0.0, 1.0, 0.0, 1.0 }\n"
          "IMM[1] FLT32 { 1.0, 0.0, 1.0, 1.0 }\n"
          "  0: MOV OUT[0], IMM[0]\n"
          "  1: MOV OUT[1], IMM[1]\n"
          "  2: END\n";
       memset(&fs, 0, sizeof(fs));
       fs_handle = ctx_handle++;
       virgl_encode_shader_state(&ctx, fs_handle, PIPE_SHADER_FRAGMENT, &fs, fs_text);
       virgl_encode_bind_shader(&ctx, fs_handle, PIPE_SHADER_FRAGMENT);
    }

    memset(handles, 0, sizeof(handles));
    handles[PIPE_SHADER_VERTEX] = vs_handle;
    handles[PIPE_SHADER_FRAGMENT] = fs_handle;
    virgl_encode_link_shader(&ctx, handles);

    /* 5. Depth/stencil/alpha and rasterizer states */
    dsa_handle = ctx_handle++;
    struct pipe_depth_stencil_alpha_state dsa;
    memset(&dsa, 0, sizeof(dsa));
    virgl_encode_dsa_state(&ctx, dsa_handle, &dsa);
    virgl_encode_bind_object(&ctx, dsa_handle, VIRGL_OBJECT_DSA);

    rs_handle = ctx_handle++;
    struct pipe_rasterizer_state rs;
    memset(&rs, 0, sizeof(rs));
    rs.half_pixel_center = 1;
    rs.bottom_edge_rule = 1;
    rs.depth_clip = 1;
    virgl_encode_rasterizer_state(&ctx, rs_handle, &rs);
    virgl_encode_bind_object(&ctx, rs_handle, VIRGL_OBJECT_RASTERIZER);

    struct pipe_viewport_state vp;
    memset(&vp, 0, sizeof(vp));
    vp.scale[0] = 25.0f;
    vp.scale[1] = 25.0f;
    vp.scale[2] = 0.5f;
    vp.translate[0] = 25.0f;
    vp.translate[1] = 25.0f;
    vp.translate[2] = 0.5f;
    virgl_encoder_set_viewport_states(&ctx, 0, 1, &vp);

    /* 6. Draw 1 (Dual-Source Blend):
     * Bind cbuf0 (nr_cbufs = 1, cbufs[0] = &cbsurf0.base)
     * Clear cbuf0 to red {1.0, 0.0, 0.0, 1.0}
     * Bind dual-source blend state:
     *   rt[0].blend_enable = 1, rt[0].rgb_func = PIPE_BLEND_ADD,
     *   rt[0].rgb_src_factor = PIPE_BLENDFACTOR_ONE, rt[0].rgb_dst_factor = PIPE_BLENDFACTOR_SRC1_COLOR,
     *   rt[0].alpha_func = PIPE_BLEND_ADD, rt[0].alpha_src_factor = PIPE_BLENDFACTOR_ZERO,
     *   rt[0].alpha_dst_factor = PIPE_BLENDFACTOR_ONE, rt[0].colormask = PIPE_MASK_RGBA
     */
    memset(&fb_state, 0, sizeof(fb_state));
    fb_state.nr_cbufs = 1;
    fb_state.cbufs[0] = &cbsurf0.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    red_color.f[0] = 1.0f;
    red_color.f[1] = 0.0f;
    red_color.f[2] = 0.0f;
    red_color.f[3] = 1.0f;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &red_color, 0.0, 0);

    ds_blend_handle = ctx_handle++;
    struct pipe_blend_state ds_blend;
    memset(&ds_blend, 0, sizeof(ds_blend));
    ds_blend.rt[0].blend_enable = 1;
    ds_blend.rt[0].rgb_func = PIPE_BLEND_ADD;
    ds_blend.rt[0].rgb_src_factor = PIPE_BLENDFACTOR_ONE;
    ds_blend.rt[0].rgb_dst_factor = PIPE_BLENDFACTOR_SRC1_COLOR;
    ds_blend.rt[0].alpha_func = PIPE_BLEND_ADD;
    ds_blend.rt[0].alpha_src_factor = PIPE_BLENDFACTOR_ZERO;
    ds_blend.rt[0].alpha_dst_factor = PIPE_BLENDFACTOR_ONE;
    ds_blend.rt[0].colormask = PIPE_MASK_RGBA;
    virgl_encode_blend_state(&ctx, ds_blend_handle, &ds_blend);
    virgl_encode_bind_object(&ctx, ds_blend_handle, VIRGL_OBJECT_BLEND);

    struct pipe_draw_info info;
    memset(&info, 0, sizeof(info));
    info.count = 3;
    info.mode = PIPE_PRIM_TRIANGLES;
    virgl_encoder_draw_vbo(&ctx, &info);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(1, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 1)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    /* Read back cbuf0 after Draw 1: dst = red (1,0,0), src0 = green (0,1,0), src1 = magenta (1,0,1).
     * Result = src0 * 1 + dst * src1 = (1, 1, 0, 1) yellow (0xffffff00) */
    memset(&box, 0, sizeof(box));
    box.w = 1;
    box.h = 1;
    box.d = 1;
    ret = virgl_renderer_transfer_read_iov(cb_res0.handle, ctx.ctx_id, 0, 50, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);
    uint32_t *ptr0 = cb_res0.iovs[0].iov_base;
    ck_assert_uint_eq(ptr0[0], 0xffffff00);

    /* 7. Draw 2 (Standard 2-Target MRT on Same Shader):
     * Switch blend state to standard (blend_enable = 0, colormask = PIPE_MASK_RGBA for rt[0] and rt[1])
     * Bind both cbuf0 and cbuf1 (nr_cbufs = 2)
     * Clear both to black
     * Draw with the SAME fragment shader
     */
    mrt_blend_handle = ctx_handle++;
    struct pipe_blend_state mrt_blend;
    memset(&mrt_blend, 0, sizeof(mrt_blend));
    mrt_blend.rt[0].blend_enable = 0;
    mrt_blend.rt[0].colormask = PIPE_MASK_RGBA;
    mrt_blend.rt[1].blend_enable = 0;
    mrt_blend.rt[1].colormask = PIPE_MASK_RGBA;
    virgl_encode_blend_state(&ctx, mrt_blend_handle, &mrt_blend);
    virgl_encode_bind_object(&ctx, mrt_blend_handle, VIRGL_OBJECT_BLEND);

    memset(&fb_state, 0, sizeof(fb_state));
    fb_state.nr_cbufs = 2;
    fb_state.cbufs[0] = &cbsurf0.base;
    fb_state.cbufs[1] = &cbsurf1.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    memset(&black_color, 0, sizeof(black_color));
    black_color.f[3] = 1.0f;
    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0 | PIPE_CLEAR_COLOR1, &black_color, 0.0, 0);

    virgl_encoder_draw_vbo(&ctx, &info);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(2, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 2)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    /* Read back cbuf0 (assert green 0xff00ff00) and cbuf1 (assert magenta 0xffff00ff) */
    ret = virgl_renderer_transfer_read_iov(cb_res0.handle, ctx.ctx_id, 0, 50, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);
    ck_assert_uint_eq(ptr0[0], 0xff00ff00);

    ret = virgl_renderer_transfer_read_iov(cb_res1.handle, ctx.ctx_id, 0, 50, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);
    uint32_t *ptr1 = cb_res1.iovs[0].iov_base;
    ck_assert_uint_eq(ptr1[0], 0xffff00ff);

    /* 8. Draw 3 (Switch back to cached dual-source blend on same separable shader):
     * Tests separable fragment shader relinking in vrend_use_program()
     */
    virgl_encode_bind_object(&ctx, ds_blend_handle, VIRGL_OBJECT_BLEND);

    memset(&fb_state, 0, sizeof(fb_state));
    fb_state.nr_cbufs = 1;
    fb_state.cbufs[0] = &cbsurf0.base;
    virgl_encoder_set_framebuffer_state(&ctx, &fb_state);

    virgl_encode_clear(&ctx, PIPE_CLEAR_COLOR0, &red_color, 0.0, 0);

    virgl_encoder_draw_vbo(&ctx, &info);

    ret = testvirgl_ctx_send_cmdbuf(&ctx);
    ck_assert_int_eq(ret, 0);

    testvirgl_reset_fence();
    virgl_renderer_create_fence(3, ctx.ctx_id);
    do {
       virgl_renderer_poll();
       if (testvirgl_get_last_fence() >= 3)
          break;
       nanosleep((struct timespec[]){{0, 50000}}, NULL);
    } while (1);

    ret = virgl_renderer_transfer_read_iov(cb_res0.handle, ctx.ctx_id, 0, 50, 0, &box, 0, NULL, 0);
    ck_assert_int_eq(ret, 0);
    ck_assert_uint_eq(ptr0[0], 0xffffff00);

    /* 9. Cleanup */
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, cb_res0.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, cb_res1.handle);
    virgl_renderer_ctx_detach_resource(ctx.ctx_id, vbo.handle);

    testvirgl_destroy_backed_res(&vbo);
    testvirgl_destroy_backed_res(&cb_res0);
    testvirgl_destroy_backed_res(&cb_res1);

    testvirgl_fini_ctx_cmdbuf(&ctx);
}
END_TEST

static Suite *virgl_init_suite(void)
{
  Suite *s;
  TCase *tc_core;

  s = suite_create("virgl_clear");
  tc_core = tcase_create("clear");
  tcase_add_test(tc_core, virgl_test_clear);
  tcase_add_test(tc_core, virgl_test_blit_simple);
  tcase_add_test(tc_core, virgl_test_overlap_obj_id);
  tcase_add_test(tc_core, virgl_test_large_shader);
  tcase_add_test(tc_core, virgl_test_render_simple);
  tcase_add_test(tc_core, virgl_test_render_geom_simple);
  tcase_add_test(tc_core, virgl_test_render_xfb);
  tcase_add_test(tc_core, virgl_test_set_viewport_state);
  tcase_add_test(tc_core, virgl_decode_set_scissor_state);
  tcase_add_test(tc_core, virgl_decode_set_constant_buffer);
  tcase_add_test(tc_core, virgl_decode_bind_sampler_states);
  tcase_add_test(tc_core, virgl_test_encode_sampler_view);
  tcase_add_test(tc_core, virgl_test_encode_sampler_view_fail_layers);
  tcase_add_test(tc_core, virgl_test_encode_sampler_view_texture_buffer);
  tcase_add_test(tc_core, virgl_test_create_surface_pass);
  tcase_add_test(tc_core, virgl_test_create_surface_fail_format);
  tcase_add_test(tc_core, virgl_test_create_surface_fail_layers);
  tcase_add_test(tc_core, virgl_test_create_vertex_elements_pass);
  tcase_add_test(tc_core, virgl_test_create_vertex_elements_fail);
  tcase_add_test(tc_core, virgl_test_create_shader_pass);
  tcase_add_test(tc_core, virgl_test_create_shader_fail);
  tcase_add_test(tc_core, virgl_test_clear_texture);
  tcase_add_test(tc_core, virgl_test_draw_vbo_pass);
  tcase_add_test(tc_core, virgl_test_draw_vbo_fail_indirect_missing_handle);
  tcase_add_test(tc_core, virgl_test_draw_vbo_fail_not_recoverable);
  tcase_add_test(tc_core, virgl_test_bind_images_shader_pass);
  tcase_add_test(tc_core, virgl_test_bind_images_shader_fail_layers);
  tcase_add_test(tc_core, virgl_test_query);
  tcase_add_test(tc_core, virgl_test_s8_uint_stencil_clear_and_draw);
  tcase_add_test(tc_core, virgl_test_clear_partial_integer_mrt);
  tcase_add_test(tc_core, virgl_test_null_sampler_state_unbinds_previous_sampler);
  tcase_add_test(tc_core, virgl_test_partial_constant_buffer_upload);
  tcase_add_test(tc_core, virgl_test_tbo_mid_frame_transfer_update);
  tcase_add_test(tc_core, virgl_test_dual_src_blend_and_mrt_switch);

  suite_add_tcase(s, tc_core);
  return s;

}

int main(void)
{
  Suite *s;
  SRunner *sr;
  int number_failed;

  if (getenv("VRENDTEST_USE_EGL_SURFACELESS"))
     context_flags |= VIRGL_RENDERER_USE_SURFACELESS;
   if (getenv("VRENDTEST_USE_EGL_GLES"))
      context_flags |= VIRGL_RENDERER_USE_GLES;

  s = virgl_init_suite();
  sr = srunner_create(s);

  srunner_run_all(sr, CK_NORMAL);
  number_failed = srunner_ntests_failed(sr);
  srunner_free(sr);

  return number_failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
