#pragma once
/* Tempo control for the development viewer's sound stretch (host-only).
 *
 * The stretcher plays guest sound at `tempo` input frames per output frame.
 * The right tempo is the guest's production speed (0.7 while the game runs
 * at 42 fps). The old controller reacted to a short slowdown by pushing the
 * tempo to the stretcher's 0.2 floor as soon as the retained input dipped,
 * which stretches each 31 ms segment five times over and sounds garbled.
 *
 * This governor keeps the reaction gentle:
 *   - the speed estimate may only change by a limited amount per second, so
 *     a 1 s dip to 70% plays slightly slow instead of lurching;
 *   - the retained-input feedback changes the tempo by at most a few percent
 *     (it trims latency, it does not chase every dip);
 *   - when the retained input is really at risk (the game slowed for good,
 *     for example entering a battle), the estimate may drop faster and snaps
 *     to the latest measurement - it follows the game, it does not stretch
 *     harder than the game is slow;
 *   - the tempo is smoothed and rate-limited from one output step to the next;
 *   - a floor stops extreme stretching. If even that cannot keep up (a long
 *     stall), the player fades out softly and rebuffers instead.
 * After a start or a stall the speed is unknown: the first value is taken as
 * measured and the next few are followed at a faster slew (warm-up). Every setting lives in TempoTuning and can
 * be overridden at run time with IVALICE_DEV_AUDIO_TUNING=name=value,... */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace viewer_audio {

struct TempoTuning {
    double cushion_ms=100;           // retained guest sound kept ahead of the stretcher (latency vs. dip tolerance)
    double resume_fraction=0.6;      // after a fade, resume once this share of the cushion is buffered again
    double slack_ms=200;             // retained input beyond cushion+slack is skipped (bounded latency)
    double min_tempo=0.35;           // never stretch more than 1/0.35 = 2.9x (sustained slow battles)
    double max_tempo=1.5;            // never compress more than 1.5x
    double max_correction=0.08;      // retained-input feedback changes tempo by at most +-8%
    double correction_gain=0.5;      // share of the retained-input error turned into tempo correction
    double slew_down_per_s=0.5;      // speed estimate falls at most this much per second
    double slew_up_per_s=0.35;       // and rises at most this much per second (gentle recovery)
    double step_smoothing=0.3;       // per output step (23 ms), move this share toward the new tempo
    double max_step_change=0.025;    // and never more than this per output step
    double warmup_observations=5;    // after a start or a stall, follow this many 100 ms measurements quickly
    double warmup_slew_per_s=2.0;    // ... at up to this rate (one hitch in a window cannot yank the tempo)
    double risk_level=-0.4;          // retained input below (1+risk_level) of its target = cushion at risk
    double risk_slew_down_per_s=1.2; // estimate may fall this fast while at risk (and snaps to measurements)

    // "cushion_ms=120,min_tempo=0.4". Unknown names or bad numbers are
    // rejected (false) and leave the tuning unchanged; `error` names the culprit.
    bool parse(const char* text,std::string* error=nullptr){
        TempoTuning next=*this;
        std::string all=text?text:"";
        size_t at=0;
        while(at<all.size()){
            size_t end=all.find(',',at);if(end==std::string::npos)end=all.size();
            const std::string item=all.substr(at,end-at);at=end+1;
            if(item.empty())continue;
            const size_t eq=item.find('=');
            if(eq==std::string::npos){if(error)*error=item;return false;}
            const std::string name=item.substr(0,eq);
            char* stop=nullptr;const double value=std::strtod(item.c_str()+eq+1,&stop);
            if(stop==item.c_str()+eq+1 || *stop){if(error)*error=item;return false;}
            double* field=next.field(name);
            if(!field){if(error)*error=item;return false;}
            *field=value;
        }
        if(!next.valid()){if(error)*error="out-of-range value";return false;}
        *this=next;return true;
    }
    bool valid() const{
        return cushion_ms>=20 && cushion_ms<=400 && resume_fraction>0 && resume_fraction<=1 && slack_ms>=50 &&
               min_tempo>=0.2 && min_tempo<=1 && max_tempo>=1 && max_tempo<=2 && max_correction>=0 &&
               max_correction<=0.5 && correction_gain>=0 && slew_down_per_s>0 && slew_up_per_s>0 &&
               step_smoothing>0 && step_smoothing<=1 && max_step_change>0 && warmup_observations>=0 &&
               warmup_observations<=50 && warmup_slew_per_s>0 && risk_level>-1 && risk_level<0 &&
               risk_slew_down_per_s>=slew_down_per_s;
    }
    std::string describe() const{
        char text[480];
        std::snprintf(text,sizeof(text),"cushion_ms=%.0f,resume_fraction=%.2f,slack_ms=%.0f,min_tempo=%.2f,max_tempo=%.2f,"
                      "max_correction=%.3f,correction_gain=%.2f,slew_down_per_s=%.2f,slew_up_per_s=%.2f,step_smoothing=%.2f,"
                      "max_step_change=%.3f,warmup_observations=%.0f,warmup_slew_per_s=%.2f,risk_level=%.2f,"
                      "risk_slew_down_per_s=%.2f",
                      cushion_ms,resume_fraction,slack_ms,min_tempo,max_tempo,max_correction,correction_gain,
                      slew_down_per_s,slew_up_per_s,step_smoothing,max_step_change,warmup_observations,
                      warmup_slew_per_s,risk_level,risk_slew_down_per_s);
        return text;
    }
private:
    double* field(const std::string& name){
        struct Entry{const char* name;double TempoTuning::*member;};
        static constexpr Entry entries[]={{"cushion_ms",&TempoTuning::cushion_ms},{"resume_fraction",&TempoTuning::resume_fraction},
            {"slack_ms",&TempoTuning::slack_ms},{"min_tempo",&TempoTuning::min_tempo},{"max_tempo",&TempoTuning::max_tempo},
            {"max_correction",&TempoTuning::max_correction},{"correction_gain",&TempoTuning::correction_gain},
            {"slew_down_per_s",&TempoTuning::slew_down_per_s},{"slew_up_per_s",&TempoTuning::slew_up_per_s},
            {"step_smoothing",&TempoTuning::step_smoothing},{"max_step_change",&TempoTuning::max_step_change},
            {"warmup_observations",&TempoTuning::warmup_observations},
            {"warmup_slew_per_s",&TempoTuning::warmup_slew_per_s},{"risk_level",&TempoTuning::risk_level},
            {"risk_slew_down_per_s",&TempoTuning::risk_slew_down_per_s}};
        for(const Entry& e:entries)if(name==e.name)return &(this->*e.member);
        return nullptr;
    }
};

// Turns measured guest speed and the retained-input level into a tempo.
class TempoGovernor {
public:
    explicit TempoGovernor(const TempoTuning& tuning=TempoTuning{}) : tuning_(tuning) {}
    const TempoTuning& tuning() const{return tuning_;}
    void reset(){known_=false;speed_=tempo_=measured_=1.0;level_=0;rewarm();}
    // The speed is unknown again (playback starts, or resumes after a stall):
    // follow the next measurements directly instead of slewing.
    void rewarm(){warmup_=static_cast<unsigned>(tuning_.warmup_observations);}
    // A new production-speed measurement (guest frames per wall second over
    // the nominal rate), `seconds` after the previous one. Once warmed up the
    // estimate moves toward it by at most the slew limits.
    void observe(double measured,double seconds){
        measured_=measured=std::clamp(measured,tuning_.min_tempo,tuning_.max_tempo);
        if(!known_){speed_=tempo_=measured;known_=true;if(warmup_)--warmup_;return;}
        if(warmup_){
            --warmup_;
            const double fast=tuning_.warmup_slew_per_s*seconds;
            speed_=std::clamp(measured,speed_-fast,speed_+fast);
            return;
        }
        const double down=(at_risk()?tuning_.risk_slew_down_per_s:tuning_.slew_down_per_s)*seconds;
        const double up=tuning_.slew_up_per_s*seconds;
        speed_=std::clamp(measured,speed_-down,speed_+up);
    }
    // Tempo for the next output step. `level` is retained input over its
    // target minus one (0 = on target, -0.5 = half empty).
    double next(double level){
        level_=level;
        // At risk: base on the latest measurement if it is lower than the
        // slewed estimate - follow the game, never stretch beyond it.
        const double base=at_risk()?std::min(speed_,measured_):speed_;
        const double correction=std::clamp(tuning_.correction_gain*level,-tuning_.max_correction,tuning_.max_correction);
        const double wanted=std::clamp(base*(1.0+correction),tuning_.min_tempo,tuning_.max_tempo);
        const double move=std::clamp((wanted-tempo_)*tuning_.step_smoothing,-tuning_.max_step_change,tuning_.max_step_change);
        tempo_+=move;
        return tempo_;
    }
    double speed() const{return speed_;}
    double tempo() const{return tempo_;}
    bool at_risk() const{return level_<tuning_.risk_level;}
private:
    TempoTuning tuning_;
    unsigned warmup_=static_cast<unsigned>(tuning_.warmup_observations);
    bool known_=false;
    double speed_=1.0,tempo_=1.0,measured_=1.0,level_=0;
};

} // namespace viewer_audio
