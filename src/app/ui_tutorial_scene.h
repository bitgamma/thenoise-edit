// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "app/tutorial.h"
#include "io/config.h"

namespace noise::app {

float tutorial_scene_width(float available_width, float max_height);
void draw_tutorial_scene(TutorialScene scene, double progress, io::Theme theme, float width);

} // namespace noise::app
