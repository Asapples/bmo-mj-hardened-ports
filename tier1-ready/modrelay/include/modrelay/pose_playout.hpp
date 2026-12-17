#pragma once
// Playout of received poses, in native game ticks (19.2 MHz) on the Switch.
// Poses play a little in the past. A late sample starts a new segment from
// the held pose instead of jumping the display to the latest packet or
// advancing along a segment in the past.
//
// The game derives its smoother from PosePlayout<Sample, Smoother> and
// provides, as static members of Smoother:
//   void copy(Sample& to, const Sample& from);
//   bool follows(const Sample& previous, const Sample& sample);  // same segment, no snap
//   uint32_t frames(const Sample& previous, const Sample& sample);  // source frames between the two
//   void blend(Sample& display, const Sample& target, float t);
//   constexpr uint64_t initial_frame_ticks;  // first estimate of the source frame period
//   constexpr bool adaptive_delay;   // delay of three source frames within 100..200 ms,
//                                    // instead of a fixed 100 ms with a faster catch-up
//   constexpr bool short_underrun;   // the segment after an underrun lasts at most 50 ms
// Sample needs source_epoch and source_seq.
#include <algorithm>
#include <cstdint>

namespace modrelay {

template <typename Sample, typename Smoother>
struct PosePlayout {
    static constexpr unsigned Capacity=8;
    static constexpr uint64_t TicksPerMillisecond=19200;
    static constexpr uint64_t DelayTicks=100*TicksPerMillisecond;
    static constexpr uint64_t NominalFrameTicks=320000;
    Sample display{},samples[Capacity]{};
    uint64_t times[Capacity]{},rateStart=0,frameTicks=Smoother::initial_frame_ticks;
    uint64_t playback=0,lastRender=0,renderInterval=NominalFrameTicks;
    unsigned sourceFrames=0;
    unsigned first=0,count=0;
    bool ready=false;

    static uint64_t playbackTime(uint64_t now) { return now>DelayTicks ? now-DelayTicks : 0; }
    void discardPlayed(uint64_t playback) {
        while(count>1 && times[(first+1)%Capacity]<=playback) {
            first=(first+1)%Capacity;
            --count;
        }
    }
    void reset() {
        ready=false;
        first=count=sourceFrames=0;
        rateStart=playback=lastRender=0;
        frameTicks=Smoother::initial_frame_ticks;renderInterval=NominalFrameTicks;
    }
    unsigned latest()const{return (first+count-1)%Capacity;}
    bool continuous(const Sample& p)const{
        return ready&&Smoother::follows(samples[latest()],p);
    }
    void snap(const Sample& p,uint64_t now){
        Smoother::copy(display,p);Smoother::copy(samples[0],p);
        first=0;count=1;times[0]=now;rateStart=now;
        playback=playbackTime(now);lastRender=now;
        sourceFrames=0;frameTicks=Smoother::initial_frame_ticks;renderInterval=NominalFrameTicks;ready=true;
    }
    void advance(const Sample&,uint64_t now){
        if(!ready)return;
        if(now>lastRender) {
            const auto elapsed=now-lastRender;
            lastRender=now;
            if(elapsed<=40*TicksPerMillisecond)
                renderInterval=(7*renderInterval+elapsed)/8;
            if constexpr(Smoother::adaptive_delay) {
                // Follow the normal render rate, but never repay an entire stall
                // on one displayed frame. Recover the delay a little at a time.
                const auto budget=std::clamp(renderInterval+8*TicksPerMillisecond,
                    25*TicksPerMillisecond,40*TicksPerMillisecond);
                const auto delay=std::clamp(3*frameTicks,DelayTicks,2*DelayTicks);
                const auto target=now>delay?now-delay:0;
                if(target>playback)
                    playback+=std::min({target-playback,elapsed+3*TicksPerMillisecond,budget});
            } else {
                // Keep the normal playout delay. After a stall, increase playback
                // speed with the excess delay, within a bounded step per frame.
                const auto target=playbackTime(now);
                if(target>playback) {
                    const auto normalStep=std::min(elapsed,renderInterval+4*TicksPerMillisecond);
                    const auto remaining=target-playback;
                    const auto debt=remaining>normalStep ? remaining-normalStep : 0;
                    const auto catchup=std::min(debt/4,renderInterval);
                    const auto step=std::min(normalStep+catchup,50*TicksPerMillisecond);
                    playback+=std::min(remaining,step);
                }
            }
        }
        discardPlayed(playback);
        const auto& a=samples[first];
        Smoother::copy(display,a);
        if(count<2||playback<=times[first])return;
        const unsigned next=(first+1)%Capacity;
        const float t=float(playback-times[first])/float(times[next]-times[first]);
        // Resource, visibility and packed material state remain on the same
        // delayed timeline as the armature, and are never blended numerically.
        Smoother::blend(display,samples[next],t);
    }
    void accept(const Sample& p,uint64_t now) {
        if(!ready) { snap(p,now); return; }
        const auto& last=samples[latest()];
        if(p.source_epoch==last.source_epoch) {
            const uint32_t sequenceDelta=p.source_seq-last.source_seq;
            if(!sequenceDelta || sequenceDelta>=0x80000000u) return;
        }
        if(!continuous(p)) { snap(p,now); return; }

        const uint32_t elapsedFrames=Smoother::frames(last,p);
        discardPlayed(playback);
        const unsigned previous=latest();
        const bool underrun=times[previous]<=playback;
        if(underrun) {
            // At this point the last sample is the displayed endpoint. Rebase
            // its time so the new segment starts at exactly that endpoint.
            times[previous]=playback;
            lastRender=now;
            rateStart=now;
            sourceFrames=0;
        } else if(elapsedFrames>0 && elapsedFrames<=12) {
            sourceFrames+=elapsedFrames;
            if(now-rateStart>=200*TicksPerMillisecond) {
                const auto observed=std::clamp((now-rateStart)/sourceFrames,
                    NominalFrameTicks,4*NominalFrameTicks);
                frameTicks=(3*frameTicks+observed)/4;
                sourceFrames=0;
                rateStart=now;
            }
        }

        // The source frame counter measures skipped samples independently of
        // their arrival spacing. Cap recovery time after pauses and bursts.
        const uint32_t frames=std::clamp(elapsedFrames,1u,6u);
        const auto duration=std::clamp(frameTicks*frames,
            (underrun ? 32u : 16u)*TicksPerMillisecond,
            Smoother::short_underrun && underrun ? 50*TicksPerMillisecond : DelayTicks);
        auto timestamp=times[previous]+duration;
        if(!underrun) {
            const int64_t correction=std::clamp((int64_t(now)-int64_t(timestamp))/8,
                -2*int64_t(TicksPerMillisecond),2*int64_t(TicksPerMillisecond));
            timestamp=uint64_t(int64_t(timestamp)+correction);
        }

        if(count==Capacity) {
            // Coalesce the newest queued endpoint, away from the active pair.
            // Spread the extra source motion over a bounded interval.
            const auto penultimate=(previous+Capacity-1)%Capacity;
            times[previous]=std::min(timestamp,times[penultimate]+DelayTicks);
            Smoother::copy(samples[previous],p);
            return;
        }
        const unsigned slot=(first+count)%Capacity;
        Smoother::copy(samples[slot],p);
        times[slot]=timestamp;
        ++count;
    }
};

}
