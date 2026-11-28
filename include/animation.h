/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LABWC_ANIMATION_H
#define LABWC_ANIMATION_H

#include <stdbool.h>

struct output;
struct wlr_scene_tree;

void animation_fade_in(struct wlr_scene_tree *tree, int duration_ms);
float animation_cancel(struct wlr_scene_tree *tree);
void animation_cancel_all(void);
bool animation_frame(struct output *output);

#endif
