#pragma once
// A picture without a new polygon list.
//
// When the game asks for no new list (loading, a scene that is being set up), the DS shows the last one again. That list
// is the one the 16:9 presentation has already moved: moved once more, everything at an edge stood another side width
// further out, and the area map's frame was no longer known, so the whole map moved too (area map, frames 2148 to 2155).
// It is drawn again when a texture or a 3D setting changes meanwhile. The memory of the moved windows (dev_ui::RememberedCard)
// then held places that were never on the screen, and the next real picture started from those.
// So the places are kept as the game gave them, together with that memory, and put back before such a picture is laid out.
#include "dev_text_relay.hpp"
#include <algorithm>

namespace dev_list_again {

template<class Polygon,class Vertex,class Memory> class Keeper {
    dev_text_relay::Undo<Polygon,Vertex> places;Memory before{};
    enum class List {none,as_given,kept} list=List::none; // none: not ours to write (its polygons may belong to the next list by now)
public:
    // Right after the swap, before anything moves. `fresh`: the game gave a new list; `shown`: the device took it over (with
    // its rendering off it starts the next list in the old one's place). `memory`: what this pass remembers of the last one.
    void swapped(Polygon* const* polygons,unsigned count,bool fresh,bool shown,Memory& memory){
        if(fresh)list=shown?List::as_given:List::none;
        if(list==List::as_given){places.save(polygons,count);before=memory;list=List::kept;}
        else if(list==List::kept){places.restore();memory=before;}
    }
    // A developer snapshot is written with the game's places, and the picture on the screen stays as it is.
    template<class Write> void with_given(Polygon* const* polygons,unsigned count,Write write) const{
        dev_text_relay::Undo<Polygon,Vertex> now;
        if(list==List::kept){now.save(polygons,count);places.restore();}
        write();
        if(list==List::kept)now.restore();
    }
    // Is the list on the screen ours to write?
    bool is_kept() const { return list == List::kept; }
    // What the picture before the list on the screen left behind, for a saved state; null if the list is not ours.
    const Memory* memory_before() const { return list == List::kept ? &before : nullptr; }
    // The whole list has moved to the middle of a picture of another width: these places are the given ones now.
    void moved_as_a_whole(Polygon* const* polygons, unsigned count) {
        if (is_kept()) {
            places.save(polygons, count);
        }
    }
    void loaded(){list=List::as_given;} // another list lies there now, as the game gave it
    void reset(){list=List::none;}
};

} // namespace dev_list_again
