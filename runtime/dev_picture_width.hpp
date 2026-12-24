#pragma once
// How wide a picture of the 3D engine may be. The staged renderer header (tools/prepare_dev_soft3d_source.py,
// MaxRenderWidth) and the code that names its private buffers must agree on it.
namespace picture_width {
constexpr int widest = 684;         // 16:9 for a scene over both DS screens, 384 rows
constexpr int widest_one_screen = 448; // the largest IVALICE_DEV_WIDE, 192 rows
constexpr int scanline = widest + 2; // the renderer keeps one border column at each side
}
