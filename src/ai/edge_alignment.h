// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/image.h"
#include "core/mask.h"

namespace noise::ai {

// Correct small, locally coherent residuals only at the selection boundary.
// Returns the number of supported shifts, not a second global map.
int align_edge(Image& patch, const Image& context, const Mask& selection);

}  // namespace noise::ai
