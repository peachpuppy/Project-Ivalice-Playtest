// Authored synthetic PCM only (sine tones and a fixed pseudo-random sequence).
#include "dev_window_stretch.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"stretch check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using viewer_audio::Stretcher;
constexpr double rate=32728.0,pi=3.14159265358979323846;

static std::vector<int16_t> sine(unsigned frames,double hz,double amplitude,unsigned start=0){
    std::vector<int16_t> out(2*frames);
    for(unsigned i=0;i<frames;++i){
        const double v=amplitude*std::sin(2*pi*hz*(start+i)/rate);
        out[2*i]=static_cast<int16_t>(std::lround(v));out[2*i+1]=static_cast<int16_t>(std::lround(-v));
    }
    return out;
}
static std::vector<int16_t> noise(unsigned frames){
    std::vector<int16_t> out(2*frames);uint32_t state=12345;
    for(auto& value:out){state=state*1664525u+1013904223u;value=static_cast<int16_t>(static_cast<int32_t>(state>>16)-32768)/4;}
    return out;
}
// Positive-going zero crossings per second of the left channel.
static double frequency(const std::vector<int16_t>& stereo,size_t first,size_t frames){
    unsigned crossings=0;
    for(size_t i=first+1;i<first+frames;++i)if(stereo[2*(i-1)]<0 && stereo[2*i]>=0)++crossings;
    return crossings*rate/frames;
}
static int largest_step(const std::vector<int16_t>& stereo,size_t first){
    int largest=0;
    for(size_t i=first+1;2*i<stereo.size();++i)largest=std::max(largest,std::abs(stereo[2*i]-stereo[2*(i-1)]));
    return largest;
}

// Feed `source` and stretch at a fixed tempo until the input runs short.
static std::vector<int16_t> run(const std::vector<int16_t>& source,double tempo){
    Stretcher s;std::vector<int16_t> out,block(2*Stretcher::stride);
    size_t fed=0;const size_t frames=source.size()/2;
    for(;;){
        while(!s.ready() && fed<frames){
            const unsigned n=static_cast<unsigned>(std::min<size_t>(300,frames-fed));
            CHECK(s.push(source.data()+2*fed,n)==0);fed+=n;
        }
        if(!s.ready())break;
        s.step(tempo,block.data());out.insert(out.end(),block.begin(),block.end());
    }
    return out;
}

static void check_identity(){
    // At tempo 1 the best join is the natural continuation, so after the
    // initial fade-in the output reproduces the input exactly.
    const auto source=noise(20000);
    const auto out=run(source,1.0);
    CHECK(out.size()/2>=15000);
    for(size_t i=Stretcher::overlap;2*i<out.size();++i){
        CHECK(std::abs(out[2*i]-source[2*i])<=1 && std::abs(out[2*i+1]-source[2*i+1])<=1);
    }
    for(unsigned i=0;i<Stretcher::overlap;++i)CHECK(std::abs(out[2*i])<=std::abs(source[2*i])+1); // fade-in
}

static void check_pitch_and_length(){
    for(double tempo:{0.57,0.8,0.94,1.2}){
        const auto source=sine(40000,440,12000);
        const auto out=run(source,tempo);
        const double consumed=out.size()/2.0*tempo;
        CHECK(consumed<=40000 && consumed>=40000-Stretcher::lookahead-2*Stretcher::stride); // duration follows tempo
        const double hz=frequency(out,2000,out.size()/2-2000);
        CHECK(std::abs(hz-440)<6);                     // pitch unchanged
        // A pure 440 Hz sine moves at most 0.085*amplitude per sample.
        // Joins must not add clicks.
        CHECK(largest_step(out,Stretcher::overlap)<0.15*12000);
    }
}

static void check_buffering(){
    Stretcher s;
    CHECK(s.queued()==0 && !s.ready() && s.faded());
    const auto a=sine(Stretcher::lookahead-1,300,1000);
    CHECK(s.push(a.data(),Stretcher::lookahead-1)==0 && !s.ready());
    const auto b=sine(1,300,1000);
    CHECK(s.push(b.data(),1)==0 && s.ready());
    // Retained input is bounded: the oldest frames are discarded.
    const auto big=sine(Stretcher::capacity,300,1000);
    CHECK(s.push(big.data(),Stretcher::capacity)==Stretcher::lookahead && s.queued()==Stretcher::capacity);
    const auto huge=sine(Stretcher::capacity+5,300,1000);
    CHECK(s.push(huge.data(),Stretcher::capacity+5)==Stretcher::capacity+5 && s.queued()==Stretcher::capacity);
    s.skip(Stretcher::capacity-100);CHECK(s.queued()==100);
    s.skip(1000);CHECK(s.queued()==0);
    // Repeated small pushes reuse storage without growth or loss.
    for(unsigned i=0;i<1000;++i){
        const auto chunk=sine(500,300,1000,500*i);
        CHECK(s.push(chunk.data(),500)==0);
        std::vector<int16_t> block(2*Stretcher::stride);
        while(s.queued()>4000)s.step(1.0,block.data());
    }
    CHECK(s.queued()<=4500);
    // Tempo is clamped to the supported range.
    std::vector<int16_t> block(2*Stretcher::stride);
    CHECK(s.step(0.01,block.data())==Stretcher::min_tempo);
    const auto more=sine(4000,300,1000);s.push(more.data(),4000);
    CHECK(s.step(9.0,block.data())==Stretcher::max_tempo);
}

static void check_fade(){
    Stretcher s;
    const auto source=sine(4000,440,10000);
    s.push(source.data(),4000);
    std::vector<int16_t> block(2*Stretcher::stride),tail(2*Stretcher::overlap);
    s.step(1.0,block.data());CHECK(!s.faded());
    CHECK(s.fade_out(tail.data())==Stretcher::overlap && s.faded());
    // The fade continues the waveform (no jump) and ends at silence.
    CHECK(std::abs(tail[0]-block[2*(Stretcher::stride-1)])<0.1*10000);
    CHECK(std::abs(tail[2*(Stretcher::overlap-1)])<=10000/Stretcher::overlap+1);
    for(unsigned i=1;i<Stretcher::overlap;++i)CHECK(std::abs(tail[2*i]-tail[2*(i-1)])<0.1*10000);
    // After a fade the next block starts from silence again.
    s.step(1.0,block.data());
    CHECK(std::abs(block[0])<=10000/Stretcher::overlap+1);
    // fade_out with nothing pending writes silence.
    s.fade_out(tail.data());s.fade_out(tail.data());
    for(int16_t v:tail)CHECK(v==0);
    s.reset();CHECK(s.queued()==0 && s.faded());
}

int main(){
    check_identity();
    check_pitch_and_length();
    check_buffering();
    check_fade();
    std::puts("audio stretch identity, pitch, duration, bounds, clamping and fades PASS");
    return 0;
}
