/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LABWC_ANIMATION_H
#define LABWC_ANIMATION_H

#include <stdbool.h>
#include <stdint.h>

struct output;
struct wlr_scene_node;
struct wlr_scene_tree;

void animation_fade_in(struct wlr_scene_tree *tree, int duration_ms);
void animation_fade_in_node(struct wlr_scene_node *node, int duration_ms);
void animation_fade_in_from(struct wlr_scene_tree *tree, int duration_ms, float opacity);
void animation_fade_out(struct wlr_scene_tree *tree,
	struct wlr_scene_tree *anchor, int duration_ms, uint64_t key);
float animation_drop_snapshot(uint64_t key);
float animation_cancel(struct wlr_scene_tree *tree);
void animation_cancel_all(void);
bool animation_frame(struct output *output);

#endif
