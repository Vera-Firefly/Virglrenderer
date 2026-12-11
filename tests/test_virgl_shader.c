/*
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
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#include <check.h>
#include <stdio.h>
#include <string.h>

#include "tgsi/tgsi_text.h"
#include "util/macros.h"
#include "vrend/vrend_shader.h"

static const struct {
   const char *name;
   bool use_gles;
   bool workaround;
   bool advanced_blend;
   bool sample_id;
   bool high_version;
   bool expected_sample_shading;
} cases[] = {
   { .name = "unaffected host", .advanced_blend = true },
   { .name = "affected host", .workaround = true, .advanced_blend = true,
     .expected_sample_shading = true },
   { .name = "no advanced blending", .workaround = true },
   { .name = "GLES", .use_gles = true, .workaround = true, .advanced_blend = true },
   { .name = "genuine sample ID", .sample_id = true, .expected_sample_shading = true },
   { .name = "genuine sample ID with workaround", .workaround = true,
     .advanced_blend = true, .sample_id = true, .expected_sample_shading = true },
   { .name = "GLSL 4.30", .workaround = true, .advanced_blend = true,
     .high_version = true },
};

START_TEST(shader_advanced_blend_sample_shading)
{
   struct tgsi_token tokens[1024];
   char text[512];
   unsigned blend_mask = cases[_i].advanced_blend ? (1u << BLEND_ALL) - 2 : 0;
   snprintf(text, sizeof(text),
            "FRAG\nPROPERTY FS_BLEND_EQUATION_ADVANCED %u\n"
            "DCL OUT[0], COLOR\nDCL TEMP[0]\n%s"
            "IMM[0] FLT32 {1.0, 1.0, 1.0, 1.0}\n"
            "MOV OUT[0], %s\n%sEND\n",
            blend_mask,
            cases[_i].sample_id ? "DCL SV[0], SAMPLEID\n" : "",
            cases[_i].sample_id ? "SV[0]" : "IMM[0]",
            cases[_i].high_version ? "VOTE_ALL TEMP[0], IMM[0]\n" : "");
   ck_assert(tgsi_text_translate(text, tokens, ARRAY_SIZE(tokens)));

   struct vrend_shader_cfg cfg = {
      .glsl_version = cases[_i].use_gles ? 320 : 460,
      .use_gles = cases[_i].use_gles,
      .use_core_profile = true,
      .max_draw_buffers = 1,
      .needs_advanced_blend_sample_shading = cases[_i].workaround,
   };
   struct vrend_shader_key key = {0};
   struct vrend_shader_info info = {0};
   struct vrend_variable_shader_info variable_info = {0};
   struct vrend_strarray shader;
   ck_assert(strarray_alloc(&shader, SHADER_MAX_STRINGS));
   ck_assert(vrend_convert_shader(NULL, &cfg, tokens, 0, &key, &info,
                                 &variable_info, &shader));

   const char *header = shader.strings[SHADER_STRING_VER_EXT].buf;
   const char *extension = "#extension GL_ARB_sample_shading : require\n";
   const char *found = strstr(header, extension);
   ck_assert_msg((found != NULL) == cases[_i].expected_sample_shading,
                 "%s: unexpected sample-shading requirement", cases[_i].name);
   if (found)
      ck_assert_ptr_null(strstr(found + strlen(extension), extension));

   /* The emitted version, not the host's GLSL 4.60 capability, controls this. */
   if (cases[_i].advanced_blend && !cases[_i].use_gles)
      ck_assert_ptr_nonnull(strstr(header, cases[_i].high_version ?
                                  "#version 430\n" : "#version 150\n"));

   strarray_free(&shader, true);
   free(info.sampler_arrays);
   free(info.image_arrays);
   free(info.so_names);
}
END_TEST

int main(void)
{
   Suite *suite = suite_create("vrend_shader");
   TCase *tc = tcase_create("advanced_blend");
   tcase_add_loop_test(tc, shader_advanced_blend_sample_shading, 0,
                       ARRAY_SIZE(cases));
   suite_add_tcase(suite, tc);
   SRunner *runner = srunner_create(suite);
   srunner_run_all(runner, CK_NORMAL);
   int failed = srunner_ntests_failed(runner);
   srunner_free(runner);
   return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
