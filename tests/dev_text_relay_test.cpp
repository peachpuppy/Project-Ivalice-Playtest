// A text layout made before the game uploaded the letters (runtime/dev_text_relay.hpp): story 27, frame 6578, the first
// picture of the "Aldanna Highroad" panel. Cell places from the polygon dump of that frame, blanks from the DS text.
#include "dev_text_relay.hpp"
#include "dev_area_map_panel.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)

struct Vertex {int FinalPosition[2];int HiresPosition[2];int16_t TexCoords[2];};
struct Polygon {Vertex* Vertices[10];unsigned NumVertices=4;bool Degenerate=false;int XTop=0,XBottom=0,YTop=0,YBottom=0;};
constexpr int extra=43;

static const std::string text[3]={"This road climbs southwest to the foothills","of the Aldanna Range. The quiet murmur of","running water delights the senses."};
static const std::string old_text[3]={"A road between two towns, long and winding.","Merchants use it all the year. The inn has","good beds and a very old sign out"}; // authored
static const std::vector<int> cells[3]={
    {38,44,49,51,55,59,63,68,73,78,82,86,88,90,96,101,105,109,113,118,123,127,132,138,143,147,151,155,159,164,168,172,177,182,186,190,195,200,204,209,211,213,215},
    {38,43,47,51,55,60,65,69,74,76,81,86,91,96,101,105,110,115,120,125,130,132,136,142,147,152,156,161,166,168,173,177,181,187,192,196,202,207,211,215,220},
    {38,42,47,52,57,59,64,69,73,79,84,88,93,97,101,106,111,113,115,120,125,129,133,137,141,146,151,155,159,164,169,173,178,182}};

struct Page {
    std::vector<Vertex> v;std::vector<Polygon> p;std::vector<Polygon*> list;std::vector<std::array<int,2>> ds;
    Page(){
        for(int r=0;r<3;++r)for(int x:cells[r])ds.push_back({x,138+13*r});
        v.resize(ds.size()*4);p.resize(ds.size());
        for(size_t i=0;i<ds.size();++i){
            for(int k=0;k<4;++k){Vertex& q=v[i*4+static_cast<size_t>(k)];
                q.FinalPosition[0]=ds[i][0]+extra+(k==2||k==3?16:0);q.FinalPosition[1]=ds[i][1]+(k==1||k==2?16:0);
                q.HiresPosition[0]=q.FinalPosition[0]*16;q.HiresPosition[1]=q.FinalPosition[1]*16;q.TexCoords[0]=q.TexCoords[1]=0;
                p[i].Vertices[k]=&q;}
            p[i].XTop=p[i].XBottom=ds[i][0]+extra;p[i].YTop=ds[i][1];p[i].YBottom=ds[i][1]+16;list.push_back(&p[i]);
        }
    }
    // What lay_out_area_map does with the letters in texture memory: blanks from them, then the flow.
    void lay(const std::string (&memory)[3]){
        std::vector<dev_ui::PanelGlyph> g;std::string all;
        for(int r=0;r<3;++r){std::string row=memory[r];row.resize(cells[r].size(),'x');all+=row;}
        for(size_t i=0;i<p.size();++i)g.push_back({p[i].Vertices[0]->FinalPosition[0]-extra,p[i].Vertices[0]->FinalPosition[1],all[i]==' '});
        const dev_ui::PanelGlyph name[1]={{92,124,false}};
        std::array<std::array<int,2>,256> no{},to{};
        dev_ui::flow_panel(name,1,g.data(),static_cast<int>(g.size()),-5,283,138,no,to);
        for(size_t i=0;i<p.size();++i){
            const int dx=to[i][0]+extra-p[i].Vertices[0]->FinalPosition[0],dy=to[i][1]-p[i].Vertices[0]->FinalPosition[1];
            for(unsigned k=0;k<4;++k){Vertex& q=*p[i].Vertices[k];q.FinalPosition[0]+=dx;q.HiresPosition[0]+=dx*16;q.FinalPosition[1]+=dy;q.HiresPosition[1]+=dy*16;}
            p[i].XTop+=dx;p[i].XBottom+=dx;p[i].YTop+=dy;p[i].YBottom+=dy;p[i].Degenerate=all[i]==' ' && i%2;
        }
    }
    bool same(const Page& o) const{
        for(size_t i=0;i<p.size();++i){
            if(p[i].XTop!=o.p[i].XTop || p[i].XBottom!=o.p[i].XBottom || p[i].YTop!=o.p[i].YTop || p[i].YBottom!=o.p[i].YBottom || p[i].Degenerate!=o.p[i].Degenerate)return false;
            for(unsigned k=0;k<4;++k)for(int a=0;a<2;++a)
                if(p[i].Vertices[k]->FinalPosition[a]!=o.p[i].Vertices[k]->FinalPosition[a] || p[i].Vertices[k]->HiresPosition[a]!=o.p[i].Vertices[k]->HiresPosition[a])return false;
        }
        return true;
    }
};

int main(){
    for(int r=0;r<3;++r)CHECK(text[r].size()==cells[r].size());
    const Page ds;Page right;right.lay(text);
    // Letters inside a word keep their DS distance once the right letters are there.
    CHECK(right.p[1].XTop-right.p[0].XTop==44-38 && right.p[42].XTop-right.p[41].XTop==215-213);
    Page page;dev_text_relay::Undo<Polygon,Vertex> undo;
    undo.save(page.list.data(),static_cast<unsigned>(page.list.size()));
    page.lay(old_text);                       // line 192: the previous text's letters are still in memory
    CHECK(!page.same(right));
    undo.restore();CHECK(page.same(ds));      // put back exactly
    page.lay(text);CHECK(page.same(right));   // line 215: as if the letters had been there from the start
    std::puts("dev_text_relay_test ok");
}
