#pragma once
// Is a piece at the edge of the DS screen a background that has to be drawn out to 16:9? Called by dev_geometry.cpp.
//
// A battle's background is made for the DS screen, and nothing of it lies beyond. The shadows of the benches in Unit
// Info do go on beyond. One of them can happen to begin at the edge, and drawn out it would show a bench in shadow
// colours.
#include <algorithm>

namespace dev_ui {

// The first or the last column of a polygon.
template <class Polygon> int edge_of(const Polygon& polygon, bool is_first) {
    int edge = polygon.Vertices[0]->FinalPosition[0];
    for (unsigned corner = 1; corner < polygon.NumVertices; ++corner) {
        const int x = polygon.Vertices[corner]->FinalPosition[0];
        edge = is_first ? std::min(edge, x) : std::max(edge, x);
    }
    return edge;
}

// Whether another piece of the same picture and kind lies wholly past the left (or right) edge of piece `index`.
template <class List> bool layer_goes_on_beyond(const List& list, unsigned count, unsigned index, bool left) {
    const auto& piece = *list[index];
    const int edge = edge_of(piece, left);
    for (unsigned i = 0; i < count; ++i) {
        const auto& other = *list[i];
        const bool same_layer =
            other.TexParam == piece.TexParam && other.TexPalette == piece.TexPalette && other.Attr == piece.Attr;
        if (i == index || other.Degenerate || !other.NumVertices || !same_layer) {
            continue;
        }
        if (left ? edge_of(other, false) <= edge : edge_of(other, true) >= edge) {
            return true;
        }
    }
    return false;
}

} // namespace dev_ui
