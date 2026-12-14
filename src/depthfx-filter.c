/*
XD DepthFX: GPU Blur, Neon Glow & Drop Shadow for OBS Studio
Copyright (C) 2026 bkonai00

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include <math.h>
#include <stdlib.h>

#include <obs-module.h>
#include <graphics/graphics.h>
#include <graphics/matrix4.h>
#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <util/platform.h>

#include <plugin-support.h>
#include "depthfx-filter.h"

#define SETTING_EXTEND_BOUNDS "extend_bounds"

#define SETTING_BLUR_MODE "blur_mode"
#define SETTING_BLUR_RADIUS "blur_radius"
#define SETTING_BLUR_TINT "blur_tint"
#define SETTING_FOCUS_X "focus_x"
#define SETTING_FOCUS_Y "focus_y"
#define SETTING_FOCUS_W "focus_w"
#define SETTING_FOCUS_H "focus_h"
#define SETTING_FOCUS_SOFTNESS "focus_softness"
#define SETTING_CARD_RADIUS "card_radius"
#define SETTING_CARD_PADDING "card_padding"

#define SETTING_SHADOW_ENABLED "shadow_enabled"
#define SETTING_SHADOW_OFFSET_X "shadow_offset_x"
#define SETTING_SHADOW_OFFSET_Y "shadow_offset_y"
#define SETTING_SHADOW_BLUR "shadow_blur"
#define SETTING_SHADOW_SPREAD "shadow_spread"
#define SETTING_SHADOW_OPACITY "shadow_opacity"
#define SETTING_SHADOW_COLOR "shadow_color"

#define SETTING_GLOW_ENABLED "glow_enabled"
#define SETTING_GLOW_MODE "glow_mode"
#define SETTING_GLOW_RADIUS "glow_radius"
#define SETTING_GLOW_INTENSITY "glow_intensity"
#define SETTING_GLOW_COLOR_A "glow_color_a"
#define SETTING_GLOW_COLOR_B "glow_color_b"
#define SETTING_GLOW_SPEED "glow_speed"

#define SETTING_FG_OPACITY "fg_opacity"

#define MAX_PAD_PX 160
#define PYR_LEVELS 4

enum depthfx_blur_mode {
	BLUR_MODE_NONE = 0,
	BLUR_MODE_FULL = 1,
	BLUR_MODE_FROSTED_CARD = 2,
	BLUR_MODE_RADIAL_BG = 3,
};

enum depthfx_glow_mode {
	GLOW_MODE_SOLID = 0,
	GLOW_MODE_GRADIENT = 1,
	GLOW_MODE_RAINBOW = 2,
};

struct depthfx_filter {
	obs_source_t *context;

	/* Pad effect */
	gs_effect_t *effect_pad;
	gs_eparam_t *pad_image;
	gs_eparam_t *pad_out_size;
	gs_eparam_t *pad_src_size;
	gs_eparam_t *pad_px_param;

	/* Kawase blur effect */
	gs_effect_t *effect_kawase;
	gs_eparam_t *kawase_image;
	gs_eparam_t *kawase_texel_size;
	gs_eparam_t *kawase_offset_param;

	/* Composite effect */
	gs_effect_t *effect;
	gs_eparam_t *param_image;
	gs_eparam_t *param_blur_tex;
	gs_eparam_t *param_shadow_tex;
	gs_eparam_t *param_glow_tex;
	gs_eparam_t *param_out_size;
	gs_eparam_t *param_src_size;
	gs_eparam_t *param_pad_px;
	gs_eparam_t *param_blur_mode;
	gs_eparam_t *param_blur_tint;
	gs_eparam_t *param_card_radius;
	gs_eparam_t *param_card_padding;
	gs_eparam_t *param_focus_center;
	gs_eparam_t *param_focus_radius;
	gs_eparam_t *param_focus_softness;
	gs_eparam_t *param_shadow_enabled;
	gs_eparam_t *param_shadow_offset_uv;
	gs_eparam_t *param_shadow_spread;
	gs_eparam_t *param_shadow_opacity;
	gs_eparam_t *param_shadow_color;
	gs_eparam_t *param_glow_enabled;
	gs_eparam_t *param_glow_mode;
	gs_eparam_t *param_glow_intensity;
	gs_eparam_t *param_glow_color_a;
	gs_eparam_t *param_glow_color_b;
	gs_eparam_t *param_anim_time;
	gs_eparam_t *param_fg_opacity;

	gs_texrender_t *tex_src;
	gs_texrender_t *tex_pad;
	gs_texrender_t *tex_blur_out;
	gs_texrender_t *tex_shadow_out;
	gs_texrender_t *tex_glow_out;
	gs_texrender_t *tex_pyr[PYR_LEVELS];
	enum gs_color_format active_format;

	bool extend_bounds;

	int blur_mode;
	float blur_radius;
	struct vec4 blur_tint;
	float focus_x;
	float focus_y;
	float focus_w;
	float focus_h;
	float focus_softness;
	float card_radius;
	float card_padding;

	bool shadow_enabled;
	float shadow_offset_x;
	float shadow_offset_y;
	float shadow_blur;
	float shadow_spread;
	float shadow_opacity;
	struct vec4 shadow_color;

	bool glow_enabled;
	int glow_mode;
	float glow_radius;
	float glow_intensity;
	struct vec4 glow_color_a;
	struct vec4 glow_color_b;
	float glow_speed;

	float fg_opacity;
	float anim_phase;
};

static const char *depthfx_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("XDDepthFX");
}

static void destroy_texrenders(struct depthfx_filter *filter)
{
	if (filter->tex_src) {
		gs_texrender_destroy(filter->tex_src);
		filter->tex_src = NULL;
	}
	if (filter->tex_pad) {
		gs_texrender_destroy(filter->tex_pad);
		filter->tex_pad = NULL;
	}
	if (filter->tex_blur_out) {
		gs_texrender_destroy(filter->tex_blur_out);
		filter->tex_blur_out = NULL;
	}
	if (filter->tex_shadow_out) {
		gs_texrender_destroy(filter->tex_shadow_out);
		filter->tex_shadow_out = NULL;
	}
	if (filter->tex_glow_out) {
		gs_texrender_destroy(filter->tex_glow_out);
		filter->tex_glow_out = NULL;
	}
	for (int i = 0; i < PYR_LEVELS; i++) {
		if (filter->tex_pyr[i]) {
			gs_texrender_destroy(filter->tex_pyr[i]);
			filter->tex_pyr[i] = NULL;
		}
	}
}

static gs_texrender_t *ensure_texrender(gs_texrender_t **slot, enum gs_color_format fmt)
{
	if (!*slot)
		*slot = gs_texrender_create(fmt, GS_ZS_NONE);
	return *slot;
}

static void cache_effect_params(struct depthfx_filter *filter)
{
	if (filter->effect_pad) {
		filter->pad_image = gs_effect_get_param_by_name(filter->effect_pad, "image");
		filter->pad_out_size = gs_effect_get_param_by_name(filter->effect_pad, "out_size");
		filter->pad_src_size = gs_effect_get_param_by_name(filter->effect_pad, "src_size");
		filter->pad_px_param = gs_effect_get_param_by_name(filter->effect_pad, "pad_px");
	}

	if (filter->effect_kawase) {
		filter->kawase_image = gs_effect_get_param_by_name(filter->effect_kawase, "image");
		filter->kawase_texel_size = gs_effect_get_param_by_name(filter->effect_kawase, "texel_size");
		filter->kawase_offset_param = gs_effect_get_param_by_name(filter->effect_kawase, "kawase_offset");
	}

	gs_effect_t *ef = filter->effect;
	if (ef) {
		filter->param_image = gs_effect_get_param_by_name(ef, "image");
		filter->param_blur_tex = gs_effect_get_param_by_name(ef, "blur_tex");
		filter->param_shadow_tex = gs_effect_get_param_by_name(ef, "shadow_tex");
		filter->param_glow_tex = gs_effect_get_param_by_name(ef, "glow_tex");
		filter->param_out_size = gs_effect_get_param_by_name(ef, "out_size");
		filter->param_src_size = gs_effect_get_param_by_name(ef, "src_size");
		filter->param_pad_px = gs_effect_get_param_by_name(ef, "pad_px");
		filter->param_blur_mode = gs_effect_get_param_by_name(ef, "blur_mode");
		filter->param_blur_tint = gs_effect_get_param_by_name(ef, "blur_tint");
		filter->param_card_radius = gs_effect_get_param_by_name(ef, "card_radius");
		filter->param_card_padding = gs_effect_get_param_by_name(ef, "card_padding");
		filter->param_focus_center = gs_effect_get_param_by_name(ef, "focus_center");
		filter->param_focus_radius = gs_effect_get_param_by_name(ef, "focus_radius");
		filter->param_focus_softness = gs_effect_get_param_by_name(ef, "focus_softness");
		filter->param_shadow_enabled = gs_effect_get_param_by_name(ef, "shadow_enabled");
		filter->param_shadow_offset_uv = gs_effect_get_param_by_name(ef, "shadow_offset_uv");
		filter->param_shadow_spread = gs_effect_get_param_by_name(ef, "shadow_spread");
		filter->param_shadow_opacity = gs_effect_get_param_by_name(ef, "shadow_opacity");
		filter->param_shadow_color = gs_effect_get_param_by_name(ef, "shadow_color");
		filter->param_glow_enabled = gs_effect_get_param_by_name(ef, "glow_enabled");
		filter->param_glow_mode = gs_effect_get_param_by_name(ef, "glow_mode");
		filter->param_glow_intensity = gs_effect_get_param_by_name(ef, "glow_intensity");
		filter->param_glow_color_a = gs_effect_get_param_by_name(ef, "glow_color_a");
		filter->param_glow_color_b = gs_effect_get_param_by_name(ef, "glow_color_b");
		filter->param_anim_time = gs_effect_get_param_by_name(ef, "anim_time");
		filter->param_fg_opacity = gs_effect_get_param_by_name(ef, "fg_opacity");
	}
}

static uint32_t compute_pad_px(const struct depthfx_filter *filter)
{
	if (!filter->extend_bounds)
		return 0;

	float need = 0.0f;

	if (filter->shadow_enabled && filter->shadow_opacity > 0.001f) {
		const float ox = fabsf(filter->shadow_offset_x);
		const float oy = fabsf(filter->shadow_offset_y);
		const float max_off = (ox > oy) ? ox : oy;
		const float s_need = filter->shadow_blur * 1.4f + max_off + 4.0f;
		if (s_need > need)
			need = s_need;
	}

	if (filter->glow_enabled && filter->glow_intensity > 0.001f) {
		const float g_need = filter->glow_radius * 1.5f + 4.0f;
		if (g_need > need)
			need = g_need;
	}

	if (filter->blur_mode == BLUR_MODE_FROSTED_CARD) {
		const float c_need = filter->card_padding + 6.0f;
		if (c_need > need)
			need = c_need;
	}

	int pad = (int)ceilf(need);
	if (pad < 0)
		pad = 0;
	if (pad > MAX_PAD_PX)
		pad = MAX_PAD_PX;
	if ((pad & 1) != 0)
		pad += 1;
	return (uint32_t)pad;
}

static void depthfx_update(void *data, obs_data_t *settings)
{
	struct depthfx_filter *filter = data;

	filter->extend_bounds = obs_data_get_bool(settings, SETTING_EXTEND_BOUNDS);

	filter->blur_mode = (int)obs_data_get_int(settings, SETTING_BLUR_MODE);
	filter->blur_radius = (float)obs_data_get_double(settings, SETTING_BLUR_RADIUS);
	vec4_from_rgba(&filter->blur_tint, (uint32_t)obs_data_get_int(settings, SETTING_BLUR_TINT));
	filter->focus_x = (float)obs_data_get_double(settings, SETTING_FOCUS_X) * 0.01f;
	filter->focus_y = (float)obs_data_get_double(settings, SETTING_FOCUS_Y) * 0.01f;
	filter->focus_w = (float)obs_data_get_double(settings, SETTING_FOCUS_W) * 0.01f;
	filter->focus_h = (float)obs_data_get_double(settings, SETTING_FOCUS_H) * 0.01f;
	filter->focus_softness = (float)obs_data_get_double(settings, SETTING_FOCUS_SOFTNESS) * 0.01f;
	filter->card_radius = (float)obs_data_get_double(settings, SETTING_CARD_RADIUS);
	filter->card_padding = (float)obs_data_get_double(settings, SETTING_CARD_PADDING);

	filter->shadow_enabled = obs_data_get_bool(settings, SETTING_SHADOW_ENABLED);
	filter->shadow_offset_x = (float)obs_data_get_double(settings, SETTING_SHADOW_OFFSET_X);
	filter->shadow_offset_y = (float)obs_data_get_double(settings, SETTING_SHADOW_OFFSET_Y);
	filter->shadow_blur = (float)obs_data_get_double(settings, SETTING_SHADOW_BLUR);
	filter->shadow_spread = (float)obs_data_get_double(settings, SETTING_SHADOW_SPREAD) * 0.01f;
	filter->shadow_opacity = (float)obs_data_get_double(settings, SETTING_SHADOW_OPACITY) * 0.01f;
	vec4_from_rgba(&filter->shadow_color, (uint32_t)obs_data_get_int(settings, SETTING_SHADOW_COLOR));

	filter->glow_enabled = obs_data_get_bool(settings, SETTING_GLOW_ENABLED);
	filter->glow_mode = (int)obs_data_get_int(settings, SETTING_GLOW_MODE);
	filter->glow_radius = (float)obs_data_get_double(settings, SETTING_GLOW_RADIUS);
	filter->glow_intensity = (float)obs_data_get_double(settings, SETTING_GLOW_INTENSITY) * 0.01f;
	vec4_from_rgba(&filter->glow_color_a, (uint32_t)obs_data_get_int(settings, SETTING_GLOW_COLOR_A));
	vec4_from_rgba(&filter->glow_color_b, (uint32_t)obs_data_get_int(settings, SETTING_GLOW_COLOR_B));
	filter->glow_speed = (float)obs_data_get_double(settings, SETTING_GLOW_SPEED);

	filter->fg_opacity = (float)obs_data_get_double(settings, SETTING_FG_OPACITY) * 0.01f;
}

static void *depthfx_create(obs_data_t *settings, obs_source_t *source)
{
	struct depthfx_filter *filter = bzalloc(sizeof(struct depthfx_filter));
	filter->context = source;
	filter->active_format = GS_RGBA;

	char *pad_path = obs_module_file("effects/depthfx_pad.effect");
	char *kawase_path = obs_module_file("effects/depthfx_kawase.effect");
	char *effect_path = obs_module_file("effects/depthfx.effect");

	obs_enter_graphics();
	filter->effect_pad = gs_effect_create_from_file(pad_path, NULL);
	filter->effect_kawase = gs_effect_create_from_file(kawase_path, NULL);
	filter->effect = gs_effect_create_from_file(effect_path, NULL);
	obs_leave_graphics();

	bfree(pad_path);
	bfree(kawase_path);
	bfree(effect_path);

	if (!filter->effect_pad || !filter->effect_kawase || !filter->effect) {
		obs_log(LOG_ERROR, "Failed to load one or more XD DepthFX .effect shaders");
		obs_enter_graphics();
		if (filter->effect_pad)
			gs_effect_destroy(filter->effect_pad);
		if (filter->effect_kawase)
			gs_effect_destroy(filter->effect_kawase);
		if (filter->effect)
			gs_effect_destroy(filter->effect);
		obs_leave_graphics();
		bfree(filter);
		return NULL;
	}

	cache_effect_params(filter);
	depthfx_update(filter, settings);
	return filter;
}

static void depthfx_destroy(void *data)
{
	struct depthfx_filter *filter = data;

	obs_enter_graphics();
	destroy_texrenders(filter);
	if (filter->effect_pad) {
		gs_effect_destroy(filter->effect_pad);
		filter->effect_pad = NULL;
	}
	if (filter->effect_kawase) {
		gs_effect_destroy(filter->effect_kawase);
		filter->effect_kawase = NULL;
	}
	if (filter->effect) {
		gs_effect_destroy(filter->effect);
		filter->effect = NULL;
	}
	obs_leave_graphics();

	bfree(filter);
}

static void depthfx_defaults(obs_data_t *settings)
{
	obs_data_set_default_bool(settings, SETTING_EXTEND_BOUNDS, true);

	obs_data_set_default_int(settings, SETTING_BLUR_MODE, BLUR_MODE_NONE);
	obs_data_set_default_double(settings, SETTING_BLUR_RADIUS, 18.0);
	obs_data_set_default_int(settings, SETTING_BLUR_TINT, 0x00000000);
	obs_data_set_default_double(settings, SETTING_FOCUS_X, 50.0);
	obs_data_set_default_double(settings, SETTING_FOCUS_Y, 45.0);
	obs_data_set_default_double(settings, SETTING_FOCUS_W, 32.0);
	obs_data_set_default_double(settings, SETTING_FOCUS_H, 42.0);
	obs_data_set_default_double(settings, SETTING_FOCUS_SOFTNESS, 30.0);
	obs_data_set_default_double(settings, SETTING_CARD_RADIUS, 24.0);
	obs_data_set_default_double(settings, SETTING_CARD_PADDING, 14.0);

	obs_data_set_default_bool(settings, SETTING_SHADOW_ENABLED, true);
	obs_data_set_default_double(settings, SETTING_SHADOW_OFFSET_X, 8.0);
	obs_data_set_default_double(settings, SETTING_SHADOW_OFFSET_Y, 14.0);
	obs_data_set_default_double(settings, SETTING_SHADOW_BLUR, 24.0);
	obs_data_set_default_double(settings, SETTING_SHADOW_SPREAD, 8.0);
	obs_data_set_default_double(settings, SETTING_SHADOW_OPACITY, 72.0);
	obs_data_set_default_int(settings, SETTING_SHADOW_COLOR, 0xFF000000);

	obs_data_set_default_bool(settings, SETTING_GLOW_ENABLED, false);
	obs_data_set_default_int(settings, SETTING_GLOW_MODE, GLOW_MODE_SOLID);
	obs_data_set_default_double(settings, SETTING_GLOW_RADIUS, 20.0);
	obs_data_set_default_double(settings, SETTING_GLOW_INTENSITY, 135.0);
	obs_data_set_default_int(settings, SETTING_GLOW_COLOR_A, 0xFFFFE500);
	obs_data_set_default_int(settings, SETTING_GLOW_COLOR_B, 0xFFF65C8B);
	obs_data_set_default_double(settings, SETTING_GLOW_SPEED, 1.2);

	obs_data_set_default_double(settings, SETTING_FG_OPACITY, 100.0);
}

static bool prop_blur_changed(obs_properties_t *props, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(p);
	const int mode = (int)obs_data_get_int(settings, SETTING_BLUR_MODE);
	const bool active = (mode != BLUR_MODE_NONE);
	const bool is_radial = (mode == BLUR_MODE_RADIAL_BG);
	const bool is_card = (mode == BLUR_MODE_FROSTED_CARD);

	obs_property_set_visible(obs_properties_get(props, SETTING_BLUR_RADIUS), active);
	obs_property_set_visible(obs_properties_get(props, SETTING_BLUR_TINT), active);
	obs_property_set_visible(obs_properties_get(props, SETTING_FOCUS_X), is_radial);
	obs_property_set_visible(obs_properties_get(props, SETTING_FOCUS_Y), is_radial);
	obs_property_set_visible(obs_properties_get(props, SETTING_FOCUS_W), is_radial);
	obs_property_set_visible(obs_properties_get(props, SETTING_FOCUS_H), is_radial);
	obs_property_set_visible(obs_properties_get(props, SETTING_FOCUS_SOFTNESS), is_radial);
	obs_property_set_visible(obs_properties_get(props, SETTING_CARD_RADIUS), is_card);
	obs_property_set_visible(obs_properties_get(props, SETTING_CARD_PADDING), is_card);
	return true;
}

static bool prop_shadow_changed(obs_properties_t *props, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(p);
	const bool en = obs_data_get_bool(settings, SETTING_SHADOW_ENABLED);
	obs_property_set_visible(obs_properties_get(props, SETTING_SHADOW_OFFSET_X), en);
	obs_property_set_visible(obs_properties_get(props, SETTING_SHADOW_OFFSET_Y), en);
	obs_property_set_visible(obs_properties_get(props, SETTING_SHADOW_BLUR), en);
	obs_property_set_visible(obs_properties_get(props, SETTING_SHADOW_SPREAD), en);
	obs_property_set_visible(obs_properties_get(props, SETTING_SHADOW_OPACITY), en);
	obs_property_set_visible(obs_properties_get(props, SETTING_SHADOW_COLOR), en);
	return true;
}

static bool prop_glow_changed(obs_properties_t *props, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(p);
	const bool en = obs_data_get_bool(settings, SETTING_GLOW_ENABLED);
	const int mode = (int)obs_data_get_int(settings, SETTING_GLOW_MODE);

	obs_property_set_visible(obs_properties_get(props, SETTING_GLOW_MODE), en);
	obs_property_set_visible(obs_properties_get(props, SETTING_GLOW_RADIUS), en);
	obs_property_set_visible(obs_properties_get(props, SETTING_GLOW_INTENSITY), en);
	obs_property_set_visible(obs_properties_get(props, SETTING_GLOW_COLOR_A), en && mode != GLOW_MODE_RAINBOW);
	obs_property_set_visible(obs_properties_get(props, SETTING_GLOW_COLOR_B), en && mode == GLOW_MODE_GRADIENT);
	obs_property_set_visible(obs_properties_get(props, SETTING_GLOW_SPEED), en && mode == GLOW_MODE_RAINBOW);
	return true;
}

static obs_properties_t *depthfx_properties(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();

	obs_properties_t *g_canvas = obs_properties_create();
	obs_properties_add_bool(g_canvas, SETTING_EXTEND_BOUNDS, obs_module_text("ExtendBounds"));
	obs_properties_add_float_slider(g_canvas, SETTING_FG_OPACITY, obs_module_text("SourceOpacity"), 0.0, 100.0, 1.0);
	obs_properties_add_group(props, "group_canvas", obs_module_text("GroupCanvas"), OBS_GROUP_NORMAL, g_canvas);

	obs_properties_t *g_shadow = obs_properties_create();
	obs_property_t *p_sh_en =
		obs_properties_add_bool(g_shadow, SETTING_SHADOW_ENABLED, obs_module_text("ShadowEnabled"));
	obs_property_set_modified_callback(p_sh_en, prop_shadow_changed);
	obs_properties_add_float_slider(g_shadow, SETTING_SHADOW_OFFSET_X, obs_module_text("ShadowOffsetX"), -120.0,
					120.0, 1.0);
	obs_properties_add_float_slider(g_shadow, SETTING_SHADOW_OFFSET_Y, obs_module_text("ShadowOffsetY"), -120.0,
					120.0, 1.0);
	obs_properties_add_float_slider(g_shadow, SETTING_SHADOW_BLUR, obs_module_text("ShadowBlur"), 0.0, 80.0, 0.5);
	obs_properties_add_float_slider(g_shadow, SETTING_SHADOW_SPREAD, obs_module_text("ShadowSpread"), 0.0, 85.0,
					1.0);
	obs_properties_add_float_slider(g_shadow, SETTING_SHADOW_OPACITY, obs_module_text("ShadowOpacity"), 0.0, 100.0,
					1.0);
	obs_properties_add_color_alpha(g_shadow, SETTING_SHADOW_COLOR, obs_module_text("ShadowColor"));
	obs_properties_add_group(props, "group_shadow", obs_module_text("GroupShadow"), OBS_GROUP_NORMAL, g_shadow);

	obs_properties_t *g_glow = obs_properties_create();
	obs_property_t *p_gl_en = obs_properties_add_bool(g_glow, SETTING_GLOW_ENABLED, obs_module_text("GlowEnabled"));
	obs_property_set_modified_callback(p_gl_en, prop_glow_changed);
	obs_property_t *p_gl_mode = obs_properties_add_list(g_glow, SETTING_GLOW_MODE, obs_module_text("GlowMode"),
							  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p_gl_mode, obs_module_text("GlowMode.Solid"), GLOW_MODE_SOLID);
	obs_property_list_add_int(p_gl_mode, obs_module_text("GlowMode.Gradient"), GLOW_MODE_GRADIENT);
	obs_property_list_add_int(p_gl_mode, obs_module_text("GlowMode.Rainbow"), GLOW_MODE_RAINBOW);
	obs_property_set_modified_callback(p_gl_mode, prop_glow_changed);
	obs_properties_add_float_slider(g_glow, SETTING_GLOW_RADIUS, obs_module_text("GlowRadius"), 1.0, 80.0, 0.5);
	obs_properties_add_float_slider(g_glow, SETTING_GLOW_INTENSITY, obs_module_text("GlowIntensity"), 0.0, 300.0,
					1.0);
	obs_properties_add_color_alpha(g_glow, SETTING_GLOW_COLOR_A, obs_module_text("GlowColorA"));
	obs_properties_add_color_alpha(g_glow, SETTING_GLOW_COLOR_B, obs_module_text("GlowColorB"));
	obs_properties_add_float_slider(g_glow, SETTING_GLOW_SPEED, obs_module_text("GlowSpeed"), 0.1, 5.0, 0.1);
	obs_properties_add_group(props, "group_glow", obs_module_text("GroupGlow"), OBS_GROUP_NORMAL, g_glow);

	obs_properties_t *g_blur = obs_properties_create();
	obs_property_t *p_bl_mode = obs_properties_add_list(g_blur, SETTING_BLUR_MODE, obs_module_text("BlurMode"),
							  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p_bl_mode, obs_module_text("BlurMode.None"), BLUR_MODE_NONE);
	obs_property_list_add_int(p_bl_mode, obs_module_text("BlurMode.RadialBg"), BLUR_MODE_RADIAL_BG);
	obs_property_list_add_int(p_bl_mode, obs_module_text("BlurMode.Full"), BLUR_MODE_FULL);
	obs_property_list_add_int(p_bl_mode, obs_module_text("BlurMode.FrostedCard"), BLUR_MODE_FROSTED_CARD);
	obs_property_set_modified_callback(p_bl_mode, prop_blur_changed);
	obs_properties_add_float_slider(g_blur, SETTING_BLUR_RADIUS, obs_module_text("BlurRadius"), 0.0, 64.0, 0.5);
	obs_properties_add_color_alpha(g_blur, SETTING_BLUR_TINT, obs_module_text("BlurTint"));
	obs_properties_add_float_slider(g_blur, SETTING_FOCUS_X, obs_module_text("FocusX"), 0.0, 100.0, 0.5);
	obs_properties_add_float_slider(g_blur, SETTING_FOCUS_Y, obs_module_text("FocusY"), 0.0, 100.0, 0.5);
	obs_properties_add_float_slider(g_blur, SETTING_FOCUS_W, obs_module_text("FocusWidth"), 5.0, 100.0, 0.5);
	obs_properties_add_float_slider(g_blur, SETTING_FOCUS_H, obs_module_text("FocusHeight"), 5.0, 100.0, 0.5);
	obs_properties_add_float_slider(g_blur, SETTING_FOCUS_SOFTNESS, obs_module_text("FocusSoftness"), 2.0, 100.0,
					1.0);
	obs_properties_add_float_slider(g_blur, SETTING_CARD_RADIUS, obs_module_text("CardRadius"), 0.0, 200.0, 1.0);
	obs_properties_add_float_slider(g_blur, SETTING_CARD_PADDING, obs_module_text("CardPadding"), 0.0, 80.0, 1.0);
	obs_properties_add_group(props, "group_blur", obs_module_text("GroupBlur"), OBS_GROUP_NORMAL, g_blur);

	return props;
}

static uint32_t depthfx_get_width(void *data)
{
	struct depthfx_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	if (!target)
		return 0;
	const uint32_t w = obs_source_get_base_width(target);
	if (w == 0)
		return 0;
	return w + compute_pad_px(filter) * 2;
}

static uint32_t depthfx_get_height(void *data)
{
	struct depthfx_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	if (!target)
		return 0;
	const uint32_t h = obs_source_get_base_height(target);
	if (h == 0)
		return 0;
	return h + compute_pad_px(filter) * 2;
}

static void depthfx_tick(void *data, float seconds)
{
	struct depthfx_filter *filter = data;
	if (filter->glow_enabled && filter->glow_mode == GLOW_MODE_RAINBOW) {
		filter->anim_phase += seconds * filter->glow_speed * 0.25f;
		if (filter->anim_phase >= 1.0f)
			filter->anim_phase -= floorf(filter->anim_phase);
	}
}

static bool draw_pad_pass(struct depthfx_filter *filter, gs_texrender_t *dest, uint32_t w, uint32_t h,
			  gs_texture_t *input, const struct vec2 *out_size, const struct vec2 *src_size,
			  const struct vec2 *pad_px, const char *tech_name)
{
	if (!dest || !input || !filter->effect_pad || w == 0 || h == 0)
		return false;

	gs_texrender_reset(dest);
	if (!gs_texrender_begin(dest, w, h))
		return false;

	struct vec4 clear_color = {0};
	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_ortho(0.0f, (float)w, 0.0f, (float)h, -100.0f, 100.0f);

	gs_blend_state_push();
	gs_enable_blending(false);

	gs_effect_set_texture(filter->pad_image, input);
	gs_effect_set_vec2(filter->pad_out_size, out_size);
	gs_effect_set_vec2(filter->pad_src_size, src_size);
	gs_effect_set_vec2(filter->pad_px_param, pad_px);

	while (gs_effect_loop(filter->effect_pad, tech_name)) {
		gs_draw_sprite(input, 0, w, h);
	}

	gs_blend_state_pop();
	gs_texrender_end(dest);
	return true;
}

static bool draw_kawase_pass(struct depthfx_filter *filter, gs_texrender_t *dest, uint32_t dst_w, uint32_t dst_h,
			     gs_texture_t *input, uint32_t in_w, uint32_t in_h, float offset, const char *tech_name)
{
	if (!dest || !input || !filter->effect_kawase || dst_w == 0 || dst_h == 0 || in_w == 0 || in_h == 0)
		return false;

	gs_texrender_reset(dest);
	if (!gs_texrender_begin(dest, dst_w, dst_h))
		return false;

	struct vec4 clear_color = {0};
	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_ortho(0.0f, (float)dst_w, 0.0f, (float)dst_h, -100.0f, 100.0f);

	gs_blend_state_push();
	gs_enable_blending(false);

	struct vec2 ts = {1.0f / (float)in_w, 1.0f / (float)in_h};
	gs_effect_set_texture(filter->kawase_image, input);
	gs_effect_set_vec2(filter->kawase_texel_size, &ts);
	gs_effect_set_float(filter->kawase_offset_param, offset);

	while (gs_effect_loop(filter->effect_kawase, tech_name)) {
		gs_draw_sprite(input, 0, dst_w, dst_h);
	}

	gs_blend_state_pop();
	gs_texrender_end(dest);
	return true;
}

static gs_texture_t *run_kawase_blur(struct depthfx_filter *filter, gs_texture_t *input, uint32_t base_w,
				     uint32_t base_h, float radius_px, gs_texrender_t *dest, uint32_t dest_w,
				     uint32_t dest_h, enum gs_color_format fmt)
{
	if (!input || base_w == 0 || base_h == 0 || dest_w == 0 || dest_h == 0)
		return NULL;

	if (radius_px <= 0.25f) {
		if (draw_kawase_pass(filter, dest, dest_w, dest_h, input, base_w, base_h, 0.0f, "KawaseDown"))
			return gs_texrender_get_texture(dest);
		return input;
	}

	int steps = 1;
	float offset = radius_px * 0.25f;
	if (radius_px > 44.0f) {
		steps = 4;
		offset = radius_px / 20.0f;
	} else if (radius_px > 20.0f) {
		steps = 3;
		offset = radius_px / 12.0f;
	} else if (radius_px > 8.0f) {
		steps = 2;
		offset = radius_px / 6.0f;
	}

	if (offset < 0.25f)
		offset = 0.25f;

	uint32_t pyr_w[PYR_LEVELS];
	uint32_t pyr_h[PYR_LEVELS];
	gs_texture_t *cur_tex = input;
	uint32_t cur_w = base_w;
	uint32_t cur_h = base_h;

	for (int i = 0; i < steps; i++) {
		pyr_w[i] = (cur_w > 2) ? (cur_w / 2) : 1;
		pyr_h[i] = (cur_h > 2) ? (cur_h / 2) : 1;

		gs_texrender_t *mip = ensure_texrender(&filter->tex_pyr[i], fmt);
		if (!draw_kawase_pass(filter, mip, pyr_w[i], pyr_h[i], cur_tex, cur_w, cur_h, offset, "KawaseDown"))
			return cur_tex;

		cur_tex = gs_texrender_get_texture(mip);
		cur_w = pyr_w[i];
		cur_h = pyr_h[i];
	}

	for (int i = steps - 2; i >= 0; i--) {
		gs_texrender_t *mip = filter->tex_pyr[i];
		if (!draw_kawase_pass(filter, mip, pyr_w[i], pyr_h[i], cur_tex, cur_w, cur_h, offset, "KawaseUp"))
			return cur_tex;

		cur_tex = gs_texrender_get_texture(mip);
		cur_w = pyr_w[i];
		cur_h = pyr_h[i];
	}

	if (!draw_kawase_pass(filter, dest, dest_w, dest_h, cur_tex, cur_w, cur_h, offset, "KawaseUp"))
		return cur_tex;

	return gs_texrender_get_texture(dest);
}

static void depthfx_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);

	struct depthfx_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);

	if (!target || !filter->effect || !filter->effect_pad || !filter->effect_kawase) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	const uint32_t src_w = obs_source_get_base_width(target);
	const uint32_t src_h = obs_source_get_base_height(target);
	if (src_w == 0 || src_h == 0) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	const enum gs_color_space preferred_spaces[] = {
		GS_CS_SRGB,
		GS_CS_SRGB_16F,
		GS_CS_709_EXTENDED,
	};
	const enum gs_color_space source_space =
		obs_source_get_color_space(target, OBS_COUNTOF(preferred_spaces), preferred_spaces);
	if (source_space == GS_CS_709_EXTENDED) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	const enum gs_color_format fmt = gs_get_format_from_space(source_space);
	if (filter->active_format != fmt) {
		destroy_texrenders(filter);
		filter->active_format = fmt;
	}

	const uint32_t pad = compute_pad_px(filter);
	const uint32_t out_w = src_w + pad * 2;
	const uint32_t out_h = src_h + pad * 2;
	const uint32_t half_w = (out_w > 2) ? (out_w / 2) : 1;
	const uint32_t half_h = (out_h > 2) ? (out_h / 2) : 1;

	gs_viewport_push();
	gs_projection_push();
	gs_matrix_push();
	gs_matrix_identity();

	/* 1. Capture upstream source into tex_src */
	gs_texrender_t *tex_src_tr = ensure_texrender(&filter->tex_src, fmt);
	gs_texrender_reset(tex_src_tr);
	if (!gs_texrender_begin(tex_src_tr, src_w, src_h)) {
		gs_matrix_pop();
		gs_projection_pop();
		gs_viewport_pop();
		obs_source_skip_video_filter(filter->context);
		return;
	}

	struct vec4 clear_zero = {0};
	gs_clear(GS_CLEAR_COLOR, &clear_zero, 0.0f, 0);
	gs_ortho(0.0f, (float)src_w, 0.0f, (float)src_h, -100.0f, 100.0f);

	gs_blend_state_push();
	gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	obs_source_video_render(target);
	gs_blend_state_pop();
	gs_texrender_end(tex_src_tr);

	gs_texture_t *src_tex = gs_texrender_get_texture(tex_src_tr);
	if (!src_tex) {
		gs_matrix_pop();
		gs_projection_pop();
		gs_viewport_pop();
		return;
	}

	struct vec2 out_size_v = {(float)out_w, (float)out_h};
	struct vec2 src_size_v = {(float)src_w, (float)src_h};
	struct vec2 pad_v = {(float)pad, (float)pad};

	gs_texture_t *blur_tex = src_tex;
	gs_texture_t *shadow_tex = src_tex;
	gs_texture_t *glow_tex = src_tex;

	/* 2. Compute Source Blur if enabled */
	if (filter->blur_mode != BLUR_MODE_NONE) {
		gs_texrender_t *pad_tr = ensure_texrender(&filter->tex_pad, fmt);
		gs_texrender_t *blur_out_tr = ensure_texrender(&filter->tex_blur_out, fmt);
		if (draw_pad_pass(filter, pad_tr, out_w, out_h, src_tex, &out_size_v, &src_size_v, &pad_v,
				  "PadSource")) {
			gs_texture_t *padded = gs_texrender_get_texture(pad_tr);
			blur_tex = run_kawase_blur(filter, padded, out_w, out_h, filter->blur_radius, blur_out_tr,
						   out_w, out_h, fmt);
		}
	}

	/* 3. Extract Padded Alpha and blur for Shadow & Glow */
	const bool need_shadow = filter->shadow_enabled && filter->shadow_opacity > 0.001f;
	const bool need_glow = filter->glow_enabled && filter->glow_intensity > 0.001f;

	if (need_shadow || need_glow) {
		gs_texrender_t *pad_alpha_tr = ensure_texrender(&filter->tex_pad, fmt);
		if (draw_pad_pass(filter, pad_alpha_tr, half_w, half_h, src_tex, &out_size_v, &src_size_v, &pad_v,
				  "PadAlpha")) {
			gs_texture_t *alpha_base = gs_texrender_get_texture(pad_alpha_tr);

			if (need_shadow) {
				gs_texrender_t *sh_tr = ensure_texrender(&filter->tex_shadow_out, fmt);
				shadow_tex = run_kawase_blur(filter, alpha_base, half_w, half_h,
							     filter->shadow_blur * 0.5f, sh_tr, half_w, half_h, fmt);
			}
			if (need_glow) {
				gs_texrender_t *gl_tr = ensure_texrender(&filter->tex_glow_out, fmt);
				glow_tex = run_kawase_blur(filter, alpha_base, half_w, half_h,
							   filter->glow_radius * 0.5f, gl_tr, half_w, half_h, fmt);
			}
		}
	}

	gs_matrix_pop();
	gs_projection_pop();
	gs_viewport_pop();

	/* 4. Final Composite onto active OBS target */
	if (!blur_tex)
		blur_tex = src_tex;
	if (!shadow_tex)
		shadow_tex = src_tex;
	if (!glow_tex)
		glow_tex = src_tex;

	struct vec2 sh_off_uv = {filter->shadow_offset_x / (float)out_w, filter->shadow_offset_y / (float)out_h};

	gs_effect_set_texture(filter->param_image, src_tex);
	gs_effect_set_texture(filter->param_blur_tex, blur_tex);
	gs_effect_set_texture(filter->param_shadow_tex, shadow_tex);
	gs_effect_set_texture(filter->param_glow_tex, glow_tex);

	gs_effect_set_vec2(filter->param_out_size, &out_size_v);
	gs_effect_set_vec2(filter->param_src_size, &src_size_v);
	gs_effect_set_vec2(filter->param_pad_px, &pad_v);

	struct vec2 focus_c = {filter->focus_x, filter->focus_y};
	struct vec2 focus_r = {filter->focus_w, filter->focus_h};

	gs_effect_set_int(filter->param_blur_mode, filter->blur_mode);
	gs_effect_set_vec4(filter->param_blur_tint, &filter->blur_tint);
	gs_effect_set_float(filter->param_card_radius, filter->card_radius);
	gs_effect_set_float(filter->param_card_padding, filter->card_padding);
	gs_effect_set_vec2(filter->param_focus_center, &focus_c);
	gs_effect_set_vec2(filter->param_focus_radius, &focus_r);
	gs_effect_set_float(filter->param_focus_softness, filter->focus_softness);

	gs_effect_set_float(filter->param_shadow_enabled, need_shadow ? 1.0f : 0.0f);
	gs_effect_set_vec2(filter->param_shadow_offset_uv, &sh_off_uv);
	gs_effect_set_float(filter->param_shadow_spread, filter->shadow_spread);
	gs_effect_set_float(filter->param_shadow_opacity, filter->shadow_opacity);
	gs_effect_set_vec4(filter->param_shadow_color, &filter->shadow_color);

	gs_effect_set_float(filter->param_glow_enabled, need_glow ? 1.0f : 0.0f);
	gs_effect_set_int(filter->param_glow_mode, filter->glow_mode);
	gs_effect_set_float(filter->param_glow_intensity, filter->glow_intensity);
	gs_effect_set_vec4(filter->param_glow_color_a, &filter->glow_color_a);
	gs_effect_set_vec4(filter->param_glow_color_b, &filter->glow_color_b);
	gs_effect_set_float(filter->param_anim_time, filter->anim_phase);

	gs_effect_set_float(filter->param_fg_opacity, filter->fg_opacity);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	while (gs_effect_loop(filter->effect, "Draw")) {
		gs_draw_sprite(src_tex, 0, out_w, out_h);
	}

	gs_blend_state_pop();
}

static enum gs_color_space depthfx_get_color_space(void *data, size_t count,
						   const enum gs_color_space *preferred_spaces)
{
	UNUSED_PARAMETER(count);
	UNUSED_PARAMETER(preferred_spaces);

	const enum gs_color_space potential_spaces[] = {
		GS_CS_SRGB,
		GS_CS_SRGB_16F,
		GS_CS_709_EXTENDED,
	};

	struct depthfx_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	if (!target)
		return GS_CS_SRGB;

	return obs_source_get_color_space(target, OBS_COUNTOF(potential_spaces), potential_spaces);
}

struct obs_source_info depthfx_filter_info = {
	.id = "xd_depthfx_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB,
	.get_name = depthfx_get_name,
	.create = depthfx_create,
	.destroy = depthfx_destroy,
	.update = depthfx_update,
	.get_defaults = depthfx_defaults,
	.get_properties = depthfx_properties,
	.get_width = depthfx_get_width,
	.get_height = depthfx_get_height,
	.video_tick = depthfx_tick,
	.video_render = depthfx_render,
	.video_get_color_space = depthfx_get_color_space,
};
