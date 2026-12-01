// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "app/tutorial.h"
#include "io/config.h"

namespace noise::app {

void draw_tutorial_scene(TutorialScene scene, double progress, io::Theme theme, float max_height);

} // namespace noise::app
