// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include "animation.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_scene.h>
#include "common/mem.h"
#include "labwc.h"
#include "output.h"
#include "session-lock.h"

struct fade_rect {
	struct wl_list link;
	struct wl_listener destroy;
	struct wlr_scene_rect *rect;
	float color[4], applied[4];
};

struct fade {
	struct wl_list link, rects;
	struct wl_listener destroy;
	struct wlr_scene_node *node;
	uint64_t start_ns, duration_ns;
	float initial, opacity;
	bool snapshot;
	uint64_t key;
};

static struct wl_list fades = { &fades, &fades };

static bool
session_locked(void)
{
	return server.session_lock_manager && server.session_lock_manager->locked;
}

static uint64_t
monotonic_ns(void)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}

static float
ease_out_cubic(float progress)
{
	float remaining = 1.f - progress;
	return 1.f - remaining * remaining * remaining;
}

static void
handle_rect_destroy(struct wl_listener *listener, void *data)
{
	struct fade_rect *rect = wl_container_of(listener, rect, destroy);
	wl_list_remove(&rect->destroy.link);
	wl_list_remove(&rect->link);
	free(rect);
}

static void
apply_opacity(struct fade *fade, struct wlr_scene_node *node, float opacity)
{
	if (node->type == WLR_SCENE_NODE_BUFFER) {
		wlr_scene_buffer_set_opacity(wlr_scene_buffer_from_node(node), opacity);
	} else if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_node *child;
		wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link) {
			apply_opacity(fade, child, opacity);
		}
	} else if (node->type == WLR_SCENE_NODE_RECT) {
		struct wlr_scene_rect *rect = wlr_scene_rect_from_node(node);
		struct fade_rect *entry;
		wl_list_for_each(entry, &fade->rects, link) {
			if (entry->rect == rect) {
				goto found;
			}
		}
		if (opacity == 1.f) {
			return;
		}
		entry = znew(*entry);
		entry->rect = rect;
		entry->destroy.notify = handle_rect_destroy;
		wl_signal_add(&node->events.destroy, &entry->destroy);
		wl_list_insert(&fade->rects, &entry->link);
		memcpy(entry->applied, rect->color, sizeof(entry->applied));
		memcpy(entry->color, rect->color, sizeof(entry->color));
found:
		/* Respect theme or focus changes made during a transition. */
		if (memcmp(entry->applied, rect->color, sizeof(entry->applied))) {
			memcpy(entry->color, rect->color, sizeof(entry->color));
		}
		for (int i = 0; i < 4; ++i) {
			entry->applied[i] = entry->color[i] * opacity;
		}
		wlr_scene_rect_set_color(rect, entry->applied);
	}
}

static void
handle_destroy(struct wl_listener *listener, void *data)
{
	struct fade *fade = wl_container_of(listener, fade, destroy);
	struct fade_rect *rect, *tmp;
	wl_list_for_each_safe(rect, tmp, &fade->rects, link) {
		handle_rect_destroy(&rect->destroy, NULL);
	}
	wl_list_remove(&fade->destroy.link);
	wl_list_remove(&fade->link);
	free(fade);
}

static void
finish(struct fade *fade)
{
	if (fade->snapshot) {
		wlr_scene_node_destroy(fade->node);
	} else {
		apply_opacity(fade, fade->node, 1.f);
		handle_destroy(&fade->destroy, NULL);
	}
}

float
animation_cancel(struct wlr_scene_tree *tree)
{
	if (!tree) {
		return 1.f;
	}
	struct fade *fade;
	wl_list_for_each(fade, &fades, link) {
		if (fade->node == &tree->node) {
			float opacity = fade->opacity;
			finish(fade);
			return opacity;
		}
	}
	return 1.f;
}

void
animation_cancel_all(void)
{
	struct fade *fade, *tmp;
	wl_list_for_each_safe(fade, tmp, &fades, link) {
		finish(fade);
	}
}

static bool
contains(struct wlr_scene_node *ancestor, struct wlr_scene_node *node)
{
	for (; node; node = node->parent ? &node->parent->node : NULL) {
		if (node == ancestor) {
			return true;
		}
	}
	return false;
}

static struct output *
frame_output(struct wlr_scene_node *node)
{
	int x, y;
	if (!wlr_scene_node_coords(node, &x, &y)) {
		return NULL;
	}
	return output_nearest_to(x, y);
}

static void
start(struct wlr_scene_node *node, int duration_ms, float initial, bool snapshot,
		uint64_t key)
{
	struct output *output = frame_output(node);
	if (!output_is_usable(output)) {
		if (snapshot) {
			wlr_scene_node_destroy(node);
		}
		return;
	}

	/* A live subtree is controlled by at most one fade. */
	struct fade *fade, *tmp;
	wl_list_for_each_safe(fade, tmp, &fades, link) {
		if (contains(fade->node, node) || contains(node, fade->node)) {
			finish(fade);
		}
	}
	fade = znew(*fade);
	fade->node = node;
	fade->start_ns = monotonic_ns();
	fade->duration_ns = (uint64_t)duration_ms * 1000000;
	fade->initial = fade->opacity = initial;
	fade->snapshot = snapshot;
	fade->key = key;
	wl_list_init(&fade->rects);
	wl_list_insert(&fades, &fade->link);
	fade->destroy.notify = handle_destroy;
	wl_signal_add(&node->events.destroy, &fade->destroy);
	apply_opacity(fade, node, initial);
	wlr_output_schedule_frame(output->wlr_output);
}

void
animation_fade_in_from(struct wlr_scene_tree *tree, int duration_ms, float opacity)
{
	if (tree && duration_ms > 0 && opacity < 1.f && !session_locked()) {
		start(&tree->node, duration_ms, opacity, false, 0);
	}
}

void
animation_fade_in(struct wlr_scene_tree *tree, int duration_ms)
{
	animation_fade_in_from(tree, duration_ms, 0.f);
}

void
animation_fade_in_node(struct wlr_scene_node *node, int duration_ms)
{
	if (duration_ms > 0 && !session_locked()) {
		start(node, duration_ms, 0.f, false, 0);
	}
}

struct snapshot_copy {
	struct wlr_scene_tree *tree;
	bool copied, unsupported;
};

static bool
snapshot_accepts_input(struct wlr_scene_buffer *buffer, double *x, double *y)
{
	return false;
}

static void
copy_buffer(struct wlr_scene_buffer *source, int x, int y, void *data)
{
	struct snapshot_copy *copy = data;
	struct wlr_scene_surface *surface = wlr_scene_surface_try_from_buffer(source);
	if (surface && wlr_linux_drm_syncobj_v1_get_surface_state(surface->surface)) {
		/* A detached copy cannot participate in the client's release fencing. */
		copy->unsupported = true;
		return;
	}
	if (!source->buffer || copy->unsupported) {
		return;
	}
	/* The scene node acquires its own buffer reference. */
	struct wlr_scene_buffer *buffer = wlr_scene_buffer_create(copy->tree,
		source->buffer);
	if (!buffer) {
		copy->unsupported = true;
		return;
	}
	buffer->point_accepts_input = snapshot_accepts_input;
	wlr_scene_buffer_set_source_box(buffer, &source->src_box);
	wlr_scene_buffer_set_dest_size(buffer, source->dst_width, source->dst_height);
	wlr_scene_buffer_set_transform(buffer, source->transform);
	wlr_scene_buffer_set_filter_mode(buffer, source->filter_mode);
	wlr_scene_buffer_set_transfer_function(buffer, source->transfer_function);
	wlr_scene_buffer_set_primaries(buffer, source->primaries);
	wlr_scene_buffer_set_color_encoding(buffer, source->color_encoding);
	wlr_scene_buffer_set_color_range(buffer, source->color_range);
	wlr_scene_node_set_position(&buffer->node, x, y);
	copy->copied = true;
}

float
animation_drop_snapshot(uint64_t key)
{
	struct fade *fade;
	wl_list_for_each(fade, &fades, link) {
		if (fade->snapshot && fade->key == key) {
			float opacity = fade->opacity;
			finish(fade);
			return opacity;
		}
	}
	return 0.f;
}

void
animation_fade_out(struct wlr_scene_tree *tree, struct wlr_scene_tree *anchor,
		int duration_ms, uint64_t key)
{
	int x, y, px, py;
	if (duration_ms <= 0 || session_locked() || !tree || !anchor->node.parent
			|| !wlr_scene_node_coords(&tree->node, &x, &y)
			|| !wlr_scene_node_coords(&anchor->node.parent->node, &px, &py)) {
		return;
	}
	animation_drop_snapshot(key);
	struct snapshot_copy copy = {
		.tree = wlr_scene_tree_create(anchor->node.parent),
	};
	if (!copy.tree) {
		return;
	}
	wlr_scene_node_set_enabled(&copy.tree->node, false);
	wlr_scene_node_place_above(&copy.tree->node, &anchor->node);
	wlr_scene_node_set_position(&copy.tree->node,
		x - px - tree->node.x, y - py - tree->node.y);
	wlr_scene_node_for_each_buffer(&tree->node, copy_buffer, &copy);
	if (!copy.copied || copy.unsupported) {
		wlr_scene_node_destroy(&copy.tree->node);
		return;
	}
	float opacity = animation_cancel(tree);
	wlr_scene_node_set_enabled(&copy.tree->node, true);
	start(&copy.tree->node, duration_ms, opacity, true, key);
}

bool
animation_frame(struct output *output)
{
	if (wl_list_empty(&fades)) {
		return false;
	}
	uint64_t now = monotonic_ns();
	bool active = false;
	struct fade *fade, *tmp;
	wl_list_for_each_safe(fade, tmp, &fades, link) {
		uint64_t elapsed = now - fade->start_ns;
		struct output *driver = frame_output(fade->node);
		if (elapsed >= fade->duration_ns || !output_is_usable(driver)) {
			finish(fade);
		} else if (driver == output) {
			float target = fade->snapshot ? 0.f : 1.f;
			float progress = ease_out_cubic((float)elapsed / fade->duration_ns);
			fade->opacity = fade->initial + (target - fade->initial) * progress;
			apply_opacity(fade, fade->node, fade->opacity);
			active = true;
		}
	}
	return active;
}
