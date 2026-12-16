// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/image.h"
#include "core/mask.h"

namespace noise::ai {

// Infer drift only from paired, visible pixels outside reach. The replacement
// inherits that correction; it never contributes to it. Alpha is unchanged.
// Returns true only if the correction actually changed bytes.
bool colour_match_drift(Image& patch, const Image& original, const Mask& reach);

}  // namespace noise::ai
