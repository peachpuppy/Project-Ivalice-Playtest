#pragma once
/* Original host-only playback helper for the development viewers.
 *
 * The guest mixer produces 32728 stereo frames per *guest* second. While the
 * native runtime is slower than real time, that is fewer frames per *wall*
 * second than a sound card consumes. Playing them directly leaves gaps.
 *
 * This stretcher lengthens (or, when behind, slightly shortens) the guest
 * stream without changing its pitch. It uses WSOLA, a published general
 * technique: repeatedly copy a short segment, choosing where the next one
 * starts by searching a small window for the waveform that best matches the
 * sound already played, then cross-fade the join. Nothing here reads or writes
 * guest state; it only sees PCM already handed to the host. */
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace viewer_audio {

class Stretcher {
public:
    // Lengths in stereo frames at 32728 Hz.
    static constexpr unsigned sequence=1024;            // copied segment, 31 ms
    static constexpr unsigned overlap=256;              // cross-fade, 7.8 ms
    static constexpr unsigned seek=384;                 // alignment search, 11.7 ms
    static constexpr unsigned stride=sequence-overlap;  // output frames per step
    static constexpr unsigned lookahead=sequence+seek;  // input needed for one step
    static constexpr unsigned capacity=16384;           // retained input, 0.5 s
    static constexpr double min_tempo=0.2,max_tempo=2.0;

    Stretcher(){reset();}

    // Forget all input. The next step fades in from silence.
    void reset(){
        begin_=end_=0;fraction_=0;faded_=true;
        std::fill(held_.begin(),held_.end(),0.0f);
    }
    unsigned queued() const{return end_-begin_;}
    bool ready() const{return queued()>=lookahead;}
    // True after reset() or fade_out(): nothing audible is pending a join.
    bool faded() const{return faded_;}

    // Append interleaved stereo input. If more than `capacity` frames would be
    // retained, the oldest are discarded; returns how many were discarded.
    unsigned push(const int16_t* stereo,unsigned frames){
        unsigned dropped=0;
        if(frames>capacity){dropped+=frames-capacity;stereo+=2*(frames-capacity);frames=capacity;}
        if(queued()+frames>capacity){
            const unsigned excess=queued()+frames-capacity;
            begin_+=excess;dropped+=excess;
        }
        if(end_+frames>storage_frames){
            const unsigned kept=queued();
            std::memmove(input_.data(),input_.data()+2*begin_,sizeof(float)*2*kept);
            begin_=0;end_=kept;
        }
        float* out=input_.data()+2*end_;
        for(unsigned i=0;i<2*frames;++i)out[i]=static_cast<float>(stereo[i]);
        end_+=frames;
        return dropped;
    }
    // Discard the oldest input frames (bounded drift recovery). The next
    // step's cross-fade hides the jump.
    void skip(unsigned frames){begin_+=std::min(frames,queued());fraction_=0;}

    // Produce exactly `stride` output frames. `tempo` is input frames consumed
    // per output frame: 1 keeps duration, 0.5 doubles it. Requires ready().
    double step(double tempo,int16_t* out){
        tempo=std::clamp(tempo,min_tempo,max_tempo);
        const float* x=input_.data()+2*begin_;
        const unsigned offset=faded_?0u:best_offset(x);
        const float* segment=x+2*offset;
        for(unsigned i=0;i<overlap;++i){
            const float w=(static_cast<float>(i)+0.5f)/overlap;
            for(unsigned c=0;c<2;++c)
                out[2*i+c]=to_pcm(held_[2*i+c]*(1.0f-w)+segment[2*i+c]*w);
        }
        for(unsigned i=overlap;i<stride;++i)
            for(unsigned c=0;c<2;++c)out[2*i+c]=to_pcm(segment[2*i+c]);
        // The segment's tail continues the sound; join the next segment to it.
        std::memcpy(held_.data(),segment+2*stride,sizeof(float)*2*overlap);
        faded_=false;
        const double advance=stride*tempo+fraction_;
        const unsigned whole=static_cast<unsigned>(advance);
        fraction_=advance-whole;
        begin_+=std::min(whole,queued());
        return tempo;
    }
    // The device has fallen silent: the next step fades in. The input stays.
    void silence(){
        std::fill(held_.begin(),held_.end(),0.0f);
        faded_=true;
    }
    // When input runs out, finish the pending sound with a short fade to
    // silence instead of letting the device stop abruptly (a click).
    // Writes `overlap` frames.
    unsigned fade_out(int16_t* out){
        for(unsigned i=0;i<overlap;++i){
            const float w=1.0f-(static_cast<float>(i)+0.5f)/overlap;
            for(unsigned c=0;c<2;++c)out[2*i+c]=to_pcm(held_[2*i+c]*w);
        }
        silence();
        return overlap;
    }

private:
    static constexpr unsigned storage_frames=2*capacity;
    static int16_t to_pcm(float value){
        value=std::clamp(value,-32768.0f,32767.0f);
        return static_cast<int16_t>(std::lround(value));
    }
    // Normalized cross-correlation of the held tail against each candidate
    // start over both channels (a mono sum would cancel for opposite-phase
    // stereo). Coarse pass every 4 frames, then refine around the best.
    unsigned best_offset(const float* x) const{
        auto score=[&](unsigned k){
            const float* candidate=x+2*k;
            double cross=0,energy=0;
            for(unsigned i=0;i<2*overlap;++i){
                const double v=candidate[i];
                cross+=held_[i]*v;energy+=v*v;
            }
            return cross/std::sqrt(energy+1.0);
        };
        unsigned best=0;double best_score=score(0);
        for(unsigned k=4;k<seek;k+=4){
            const double s=score(k);
            if(s>best_score){best_score=s;best=k;}
        }
        const unsigned low=best>3?best-3:0,high=std::min(seek-1,best+3);
        for(unsigned k=low;k<=high;++k){
            const double s=score(k);
            if(s>best_score){best_score=s;best=k;}
        }
        return best;
    }
    std::vector<float> input_=std::vector<float>(2*storage_frames);
    unsigned begin_=0,end_=0;
    double fraction_=0;
    bool faded_=true;
    std::array<float,2*overlap> held_{};
};

} // namespace viewer_audio
