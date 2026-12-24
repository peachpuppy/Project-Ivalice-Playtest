#pragma once
// Lay text out again when its letters arrive after the layout.
//
// The 16:9 layout of the area map's location panel and of the Config help box measures the letters in texture memory
// (which cells are blank, how wide the last letter of a line is). It runs at line 192, right after the polygon list is
// swapped. When the text changes, the game uploads the new letters during lines 192-214 and the picture is drawn at 215,
// so the first picture of every new text was laid out by the previous text's letters: "his road climbs southwest to the
// foothill s of the Al danna Rang / e. ... T" (story 27, frame 6578; the DS shows the right text on that frame).
// At 215, if texture memory changed since the layout, the polygons are put back and laid out again.
#include <cstdint>
#include <vector>

namespace dev_text_relay {

// The polygons as they were before the layout: everything a layout may change except the list itself.
template<class Polygon,class Vertex> class Undo {
    struct P {Polygon* p;int x_top,x_bottom,y_top,y_bottom;bool degenerate;};
    struct V {Vertex* v;int x,y,hires_x,hires_y,s,t;};
    std::vector<P> polygons;std::vector<V> vertices;size_t used=0; // vertices grows only: this runs for every picture
public:
    void save(Polygon* const* list,unsigned count){
        polygons.resize(count);used=0;V* to=vertices.data();
        for(unsigned i=0;i<count;++i){
            Polygon* p=list[i];const unsigned corners=p->NumVertices;
            polygons[i]={p,p->XTop,p->XBottom,p->YTop,p->YBottom,static_cast<bool>(p->Degenerate)};
            if(vertices.size()<used+corners){vertices.resize(2*(used+corners)+1024);to=vertices.data();}
            for(unsigned k=0;k<corners;++k){Vertex* v=p->Vertices[k]; // a shared vertex is stored more than once, with the same values
                to[used++]={v,v->FinalPosition[0],v->FinalPosition[1],v->HiresPosition[0],v->HiresPosition[1],v->TexCoords[0],v->TexCoords[1]};}
        }
    }
    void restore() const{
        for(const P& s:polygons){s.p->XTop=s.x_top;s.p->XBottom=s.x_bottom;s.p->YTop=s.y_top;s.p->YBottom=s.y_bottom;s.p->Degenerate=s.degenerate;}
        for(size_t i=0;i<used;++i){const V& s=vertices[i];s.v->FinalPosition[0]=s.x;s.v->FinalPosition[1]=s.y;s.v->HiresPosition[0]=s.hires_x;s.v->HiresPosition[1]=s.hires_y;
            s.v->TexCoords[0]=static_cast<int16_t>(s.s);s.v->TexCoords[1]=static_cast<int16_t>(s.t);}
    }
};

} // namespace dev_text_relay
