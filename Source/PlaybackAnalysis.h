#pragma once
#include "MeterDSP.h"
#include <chrono>
#include <mutex>
#include <thread>

namespace yodo {
inline std::uint64_t analysisNowMs() noexcept{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
struct AnalysisView {
    std::array<float,spectrumPoints> live{},average{};
    bool haveLive=false,haveAverage=false,playing=false;
    double seconds=0.;
    std::uint64_t epoch=0;
    KeyEstimate key{};
    PinkMatch liveScore{},averageScore{};
};

// Lives with the processor rather than the editor. The worker traverses
// fixed-hop windows, so the session average and key analysis continue even
// while the editor is closed. No locks, FFTs or allocations in processBlock.
class PlaybackAnalysis {
    const SpectrumTap& tap;
    const TransportClock& clock;
    const std::atomic<double>& sampleRate;
    mutable std::mutex resultMutex;
    AnalysisView result{};
    std::atomic<bool> quitting{false};
    std::thread worker;
    void publish(const AnalysisView& v){
        const std::lock_guard<std::mutex> guard(resultMutex);
        result=v;
    }
    void run(){
        Spectrum spectrum;
        KeyDetector detector;
        AnalysisView v{};
        double previousRate=0.;
        std::uint64_t previousEpoch=std::numeric_limits<std::uint64_t>::max(),nextEnd=0,lastIdleUpdate=0;
        bool wasPlaying=false;
        while(!quitting.load(std::memory_order_relaxed)){
            const auto view=clock.view();
            const auto rate=sampleRate.load(std::memory_order_acquire);
            const bool playing=view.active(analysisNowMs());
            const bool formatChanged=rate!=previousRate;
            if(formatChanged||view.epoch!=previousEpoch||playing!=wasPlaying){
                spectrum.prepare(rate);
                detector.reset();
                v.haveLive=v.haveAverage=false;v.seconds=0.;
                v.liveScore=v.averageScore={};
                if(playing||formatChanged)v.key={};
                nextEnd=view.start+static_cast<std::uint64_t>(spectrum.windowSize());
                previousRate=rate;previousEpoch=view.epoch;wasPlaying=playing;
                v.playing=playing;v.epoch=view.epoch;
                publish(v); // clear promptly even when the host stops callbacks
            }
            if(playing){
                const auto hop=std::max<std::uint64_t>(1,static_cast<std::uint64_t>(std::lround(rate/12.)));
                const auto end=tap.count();
                const auto n=static_cast<std::uint64_t>(spectrum.windowSize());
                // In case of offline rendering / CPU starvation, retain
                // the earliest still-readable aligned frame, rather than
                // repeatedly analysing only the most recent window.
                if(end>nextEnd&&end-nextEnd+n>SpectrumTap::safeHistory){
                    const auto oldest=end-static_cast<std::uint64_t>(SpectrumTap::safeHistory)+n;
                    const auto skip=(oldest-nextEnd+hop-1)/hop;
                    nextEnd+=skip*hop;
                }
                bool changed=false;
                for(int batch=0;batch<24&&nextEnd<=end;++batch){
                    if(!spectrum.updateAt(tap,nextEnd,true))break;
                    v.key=detector.push(spectrum.pitchClasses());
                    v.seconds=static_cast<double>(nextEnd-view.start)/rate;
                    nextEnd+=hop;changed=true;
                    if(clock.view().epoch!=view.epoch)break;
                }
                if(changed&&clock.view().epoch==view.epoch){
                    v.live=spectrum.values();v.average=spectrum.average();
                    v.liveScore=spectrum.liveMatch();v.averageScore=spectrum.averageMatch();
                    v.haveLive=v.haveAverage=true;publish(v);
                }
            }else if(const auto now=analysisNowMs();now-lastIdleUpdate>=55){
                lastIdleUpdate=now;
                if(spectrum.update(tap)){
                    v.live=spectrum.values();v.haveLive=true;
                    v.liveScore=spectrum.liveMatch();v.averageScore={};
                    v.haveAverage=false;publish(v);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }
public:
    PlaybackAnalysis(const SpectrumTap& t,const TransportClock& c,const std::atomic<double>& rate):
        tap(t),clock(c),sampleRate(rate),worker([this]{run();}){}
    ~PlaybackAnalysis(){quitting.store(true,std::memory_order_relaxed);if(worker.joinable())worker.join();}
    PlaybackAnalysis(const PlaybackAnalysis&)=delete;
    PlaybackAnalysis& operator=(const PlaybackAnalysis&)=delete;
    AnalysisView read()const{
        const std::lock_guard<std::mutex> guard(resultMutex);return result;
    }
};
} // namespace yodo
