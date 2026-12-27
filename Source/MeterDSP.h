#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <iterator>
#include <memory>
#include <vector>

namespace yodo {
constexpr double pi=3.14159265358979323846;
constexpr double minHz=20.,maxHz=20000.;
constexpr float floorDb=-100.f;
constexpr int spectrumPoints=240;
constexpr std::array<const char*,12> noteNames{"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
inline double noteHz(int midi) {return 440.*std::exp2((midi-69)/12.);}
inline double freqAt(double fraction) {return minHz*std::pow(maxHz/minHz,fraction);}
inline double fractionAt(double hz) {return std::log(hz/minHz)/std::log(maxHz/minHz);}
inline int octaveFor(double hz,int key) {
    const double root=noteHz(12+std::clamp(key,0,11));
    return 12+std::clamp(key,0,11)+12*static_cast<int>(std::floor(std::log2(std::max(1.,hz)/root)+1.e-10));
}
inline float db(double v) {return static_cast<float>(std::max<double>(floorDb,10.*std::log10(std::max(v,1.e-20))));}
inline double energy(float level) {return std::pow(10.,level/10.);}
// Perceptual importance for spectral-shape errors, NOT a filter or a
// sound-level measurement. Start with the IEC A-response magnitude,
// soften its low-level weighting for musical bass, and taper upper treble.
inline double pinkImportance(double hz) {
    const auto aResponse=[](double f) {
        const double f2=f*f,p=12194.*12194.;
        return p*f2*f2/((f2+20.6*20.6)*std::sqrt((f2+107.7*107.7)*(f2+737.9*737.9))*(f2+p));
    };
    const double ratio=hz/12000.;
    return std::pow(aResponse(hz)/aResponse(1000.),.7)/std::sqrt(1.+ratio*ratio*ratio*ratio);
}
struct PinkMatch {
    float score=-1.f,errorDb=0.f;
    bool valid()const noexcept{return score>=0.f;}
};
constexpr float scoreSilenceDb=-85.f;
// Smooth broadband acoustic target in dB/octave relative to ideal pink.
// The three bends approximate natural bass and treble roll-off; they
// contain no recording-specific bins or time/pitch information.
inline double warmTargetDb(double hz) {
    const double low=100./hz,high=hz/1000.,air=hz/14000.;
    const double air2=air*air,air4=air2*air2;
    return -10.*(std::log10(1.+low*low*low*low)+std::log10(1.+high*high)
                 +std::log10(1.+air4*air4));
}
// Equal logarithmic bands (~1/3 octave), linear-power averaging.
// Compare to a bounded range from flat pink to warm acoustic balance.
// Each candidate is independently level matched; the smallest weighted
// residual determines the score. The displayed gold pink line is unchanged.
inline PinkMatch pinkMatch(const std::array<float,spectrumPoints>& curve,double rate) {
    constexpr std::size_t bands=30,pointsPerBand=spectrumPoints/bands;
    static_assert(bands*pointsPerBand==spectrumPoints);
    std::array<double,bands> levels{},weights{},warm{};
    double weightSum=0.,peak=0.;
    std::size_t used=0;
    const double limit=std::min(maxHz,rate*.49);
    for(std::size_t b=0;b<bands;++b){
        const auto first=b*pointsPerBand,last=first+pointsPerBand-1;
        if(freqAt(static_cast<double>(last)/(spectrumPoints-1))>limit)break;
        double power=0.;
        for(auto i=first;i<=last;++i){
            if(!std::isfinite(curve[i]))return {};
            power+=energy(curve[i]);
        }
        power/=static_cast<double>(pointsPerBand);
        const double hz=freqAt((static_cast<double>(first)+static_cast<double>(last))*.5/(spectrumPoints-1));
        const double weight=pinkImportance(hz);
        levels[b]=power;weights[b]=weight;warm[b]=warmTargetDb(hz);
        peak=std::max(peak,power);weightSum+=weight;++used;
    }
    if(weightSum<=0.||peak<energy(scoreSilenceDb))return {};
    std::array<double,bands> clippedDb{};
    for(std::size_t b=0;b<used;++b)
        clippedDb[b]=10.*std::log10(std::max(levels[b],peak*1.e-6));
    double best=std::numeric_limits<double>::infinity();
    // A single broadband warmth parameter, not arbitrary per-band EQ.
    // 0 = pink, 1 = warm endpoint. Fixed grid keeps the result deterministic.
    for(int step=0;step<=10;++step){
        const double blend=step/10.;
        double powerSum=0.;
        for(std::size_t b=0;b<used;++b)
            powerSum+=weights[b]*levels[b]*std::pow(10.,-blend*warm[b]/10.);
        if(powerSum<=0.)continue;
        const double levelDb=10.*std::log10(powerSum/weightSum);
        double sum=0.;
        for(std::size_t b=0;b<used;++b){
            const double residual=clippedDb[b]-blend*warm[b]-levelDb;
            sum+=weights[b]*residual*residual;
        }
        best=std::min(best,sum/weightSum);
    }
    const double error=std::sqrt(best),scaled=error/6.;
    return {static_cast<float>(100.*std::exp(-.5*scaled*scaled)),static_cast<float>(error)};
}
struct Coeff {double b0=1.,b1=0.,b2=0.,a1=0.,a2=0.;
    double power(double rate,double freq) const {
        const auto z=std::polar(1.,-2.*pi*freq/rate);
        return std::norm((b0+b1*z+b2*z*z)/(1.+a1*z+a2*z*z));
    }
};
struct Biquad {
    Coeff c; double z1=0.,z2=0.;
    void set(Coeff v) {c=v;z1=z2=0.;}
    double tick(double x) {double y=c.b0*x+z1;z1=c.b1*x-c.a1*y+z2;z2=c.b2*x-c.a2*y;return y;}
};
inline Coeff kShelf(double sr) {
    constexpr double f=1681.974450955533,G=3.999843853973347,Q=.7071752369554196;
    const double k=std::tan(pi*f/sr),vh=std::pow(10.,G/20.),vb=std::pow(vh,.4996667741545416),a=1.+k/Q+k*k;
    return {(vh+vb*k/Q+k*k)/a,2.*(k*k-vh)/a,(vh-vb*k/Q+k*k)/a,
        2.*(k*k-1.)/a,(1.-k/Q+k*k)/a};
}
inline Coeff kHighpass(double sr) {
    constexpr double f=38.13547087602444,Q=.5003270373238773;
    const double k=std::tan(pi*f/sr),a=1.+k/Q+k*k;
    return {1.,-2.,1.,2.*(k*k-1.)/a,(1.-k/Q+k*k)/a};
}
inline double pinkCorrection(double rate) {
    // A flat trace means constant energy per octave across the visible range.
    // Integrate the K-weighted power of that ideal spectrum on a log-frequency grid.
    const double hi=std::min(maxHz,rate*.499);
    const auto shelf=kShelf(rate),hp=kHighpass(rate);
    constexpr int n=2048;const double width=std::log2(hi/minHz)/n;
    double sum=0.;
    for(int i=0;i<n;++i) {
        const double f=minHz*std::exp2((i+.5)*width);
        sum+=shelf.power(rate,f)*hp.power(rate,f)*width;
    }
    return -.691+10.*std::log10(sum);
}
inline float matchedReference(float lufs,double rate) {
    return lufs<=-99.f?-30.f:static_cast<float>(lufs-pinkCorrection(rate));
}

// BS.1770 K weighting; 400 ms windows at 100 ms hops, absolute and
// relative gating. Histogram gating approximates the relative threshold
// to one 0.1-LU bin; energy sums themselves are not quantised.
class Loudness {
    static constexpr int bins=1001;
    std::array<std::array<Biquad,2>,2> filters{};
    std::array<double,4> history{};
    std::array<double,bins> sums{};
    std::array<std::uint64_t,bins> counts{};
    int hop=4800,pos=0,seen=0;
    std::size_t historyNext=0;
    double sum=0.,absoluteSum=0.;
    std::uint64_t absoluteCount=0;
    float integratedValue=floorDb,momentaryValue=floorDb;
public:
    void prepare(double rate) {
        hop=std::max(1,static_cast<int>(std::lround(rate*.1)));
        for(auto& c:filters) {c[0].set(kShelf(rate));c[1].set(kHighpass(rate));}
        reset();
    }
    void reset() {
        for(auto& c:filters)for(auto& b:c)b.set(b.c);
        history.fill(0.);sums.fill(0.);counts.fill(0);
        pos=seen=0;historyNext=0;sum=absoluteSum=0.;absoluteCount=0;
        integratedValue=momentaryValue=floorDb;
    }
    void push(float l,float r,bool stereo) {
        double a=filters[0][1].tick(filters[0][0].tick(l));
        double b=stereo?filters[1][1].tick(filters[1][0].tick(r)):0.;
        sum+=a*a+b*b;
        if(++pos<hop)return;
        history[historyNext]=sum/hop;historyNext=(historyNext+1)%history.size();
        seen=std::min(4,seen+1);pos=0;sum=0.;
        if(seen<4)return;
        const double mean=(history[0]+history[1]+history[2]+history[3])*.25;
        const double lu=-.691+10.*std::log10(std::max(mean,1.e-20));
        momentaryValue=static_cast<float>(std::max<double>(floorDb,lu));
        if(lu>=-70.) {
            const auto bin=static_cast<std::size_t>(std::clamp(static_cast<int>(std::floor((lu+70.)*10.)),0,bins-1));
            sums[bin]+=mean;++counts[bin];absoluteSum+=mean;++absoluteCount;
        }
        if(!absoluteCount)return;
        const double relative=-.691+10.*std::log10(absoluteSum/absoluteCount)-10.;
        const int from=std::clamp(static_cast<int>(std::ceil((std::max(-70.,relative)+70.)*10.-.5)),0,bins-1);
        double total=0.;std::uint64_t count=0;
        for(std::size_t i=static_cast<std::size_t>(from);i<sums.size();++i){total+=sums[i];count+=counts[i];}
        integratedValue=count?static_cast<float>(-.691+10.*std::log10(total/count)):floorDb;
    }
    float integrated()const{return integratedValue;}
    float momentary()const{return momentaryValue;}
};

inline Coeff butter(double rate,double freq,double Q,bool high) {
    const double w=2.*pi*std::clamp(freq,1.,rate*.49)/rate,c=std::cos(w),alpha=std::sin(w)/(2.*Q),a=1.+alpha;
    if(high)return {(1.+c)/(2.*a),-(1.+c)/a,(1.+c)/(2.*a),-2.*c/a,(1.-alpha)/a};
    return {(1.-c)/(2.*a),(1.-c)/a,(1.-c)/(2.*a),-2.*c/a,(1.-alpha)/a};
}
// UI-side state. Exactly one band reaches the audio thread; a temporary
// hold overrides a latched headphone solo and releasing restores the latch.
struct SoloSelection {
    int latched=-1,held=-1;
    int effective()const noexcept{return held>=0?held:latched;}
    void click(int note)noexcept{
        held=-1;
        if(note>=0)latched=latched==note?-1:note;
    }
    void hold(int note)noexcept{held=note;}
    void release()noexcept{held=-1;}
    void clear()noexcept{latched=held=-1;}
};

class Audition {
    std::array<std::array<Biquad,4>,2> filters{};
    int mode=-1;float mix=0.f,step=1.f;double rate=48000.;
    void configure(int midi) {
        mode=midi;if(midi<0)return;
        const double lo=std::max(minHz,noteHz(midi)),hi=std::min({maxHz,noteHz(midi+12),rate*.49});
        // The clipped outermost band audition still excludes out-of-display frequencies.
        for(auto& ch:filters){
            ch[0].set(butter(rate,lo,.5411961001,true));ch[1].set(butter(rate,lo,1.3065629649,true));
            ch[2].set(butter(rate,hi,.5411961001,false));ch[3].set(butter(rate,hi,1.3065629649,false));
        }
    }
public:
    void prepare(double sr){rate=sr;step=static_cast<float>(1./(.015*rate));mode=-1;mix=0.f;}
    void process(float* l,float* r,int n,int target) {
        if(target>=0 && noteHz(target)>=rate*.49)target=-1;
        if(mode<0&&target<0)return;
        for(int i=0;i<n;++i) {
            if(mode!=target&&mix==0.f)configure(target);
            if(mode<0)continue;
            const float m=mode==target?1.f:0.f;
            mix=mix<m?std::min(m,mix+step):std::max(m,mix-step);
            for(std::size_t ch=0;ch<(r?2u:1u);++ch) {
                auto* data=ch?r:l;const double dry=data[i];double wet=dry;
                wet=filters[ch][1].tick(filters[ch][0].tick(wet));
                wet=filters[ch][3].tick(filters[ch][2].tick(wet));
                if(mix>0.f)data[i]=static_cast<float>(dry+(wet-dry)*mix);
            }
        }
    }
};

// A transport epoch is changed only by the audio/host lifecycle thread.
// The analyser reads a consistent snapshot; no audio-thread locking is needed.
constexpr std::uint64_t transportTimeoutMs=750;
struct TransportView {
    std::uint64_t epoch=0,start=0,lastBlockMs=0;
    bool playing=false;
    bool active(std::uint64_t now) const noexcept {
        return playing && (now<=lastBlockMs || now-lastBlockMs<=transportTimeoutMs);
    }
};
class TransportClock {
    std::atomic<std::uint64_t> sequence{0},first{0},last{0};
    std::atomic<bool> rolling{false};
    void transition(bool play,std::uint64_t at) noexcept {
        sequence.fetch_add(1,std::memory_order_acq_rel);
        first.store(at,std::memory_order_relaxed);
        rolling.store(play,std::memory_order_relaxed);
        sequence.fetch_add(1,std::memory_order_release);
    }
public:
    void reset(std::uint64_t at=0) noexcept {transition(false,at);last.store(0,std::memory_order_release);}
    void observe(bool play,std::uint64_t now,std::uint64_t at) noexcept {
        const auto previous=last.exchange(now,std::memory_order_acq_rel);
        const bool expired=now>previous && now-previous>transportTimeoutMs;
        if(play!=rolling.load(std::memory_order_relaxed)||(play&&expired))transition(play,at);
    }
    TransportView view() const noexcept {
        for(;;){
            const auto before=sequence.load(std::memory_order_acquire);
            if(before&1u)continue;
            TransportView v{before/2,first.load(std::memory_order_relaxed),
                last.load(std::memory_order_acquire),rolling.load(std::memory_order_relaxed)};
            if(before==sequence.load(std::memory_order_acquire))return v;
        }
    }
};

using Chroma=std::array<double,12>;
struct KeyEstimate {
    int tonic=-1;bool minor=false;float confidence=0.f;
};
class KeyDetector {
    Chroma accumulated{};
    unsigned observations=0,streak=0;
    int candidate=-1;
    KeyEstimate estimate{};
    static constexpr Chroma major{6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88};
    static constexpr Chroma minor{6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17};
    static double correlation(const Chroma& features,const Chroma& profile,int tonic){
        double fx=0.,px=0.;
        for(std::size_t i=0;i<12;++i){fx+=features[i];px+=profile[i];}
        fx/=12.;px/=12.;
        double cross=0.,f2=0.,p2=0.;
        for(std::size_t i=0;i<12;++i){
            const double a=features[(i+static_cast<std::size_t>(tonic))%12]-fx,b=profile[i]-px;
            cross+=a*b;f2+=a*a;p2+=b*b;
        }
        return f2>1.e-16?cross/std::sqrt(f2*p2):0.;
    }
public:
    void reset()noexcept{accumulated.fill(0.);observations=streak=0;candidate=-1;estimate={};}
    KeyEstimate push(const Chroma& frame){
        double total=0.;for(auto v:frame)total+=v;
        if(total<1.e-9)return estimate;
        for(std::size_t i=0;i<12;++i)accumulated[i]+=frame[i]/total;
        ++observations;
        if(observations<24)return estimate;
        Chroma mean{};for(std::size_t i=0;i<12;++i)mean[i]=accumulated[i]/observations;
        const auto range=std::minmax_element(mean.begin(),mean.end());
        // Unpitched or almost uniform input has no useful tonic.
        if(*range.second-*range.first<.035){candidate=-1;streak=0;return estimate;}
        std::array<double,24> scores{};
        for(int i=0;i<24;++i)scores[static_cast<std::size_t>(i)]=correlation(mean,i<12?major:minor,i%12);
        const int best=static_cast<int>(std::distance(scores.begin(),std::max_element(scores.begin(),scores.end())));
        const double top=scores[static_cast<std::size_t>(best)];
        double other=-1.;
        for(int i=0;i<24;++i)if(i%12!=best%12)other=std::max(other,scores[static_cast<std::size_t>(i)]);
        const double gap=top-other;
        if(top<.46||gap<.035){candidate=-1;streak=0;return estimate;}
        if(candidate==best)++streak;else{candidate=best;streak=1;}
        if(streak>=5)estimate={best%12,best>=12,static_cast<float>(std::clamp(gap/.25,0.,1.))};
        return estimate;
    }
    const KeyEstimate& current()const noexcept{return estimate;}
};

// Producer writes the newest raw input samples, the editor reads a snapshot.
// Atomic floats keep the snapshot race-free under transport or editor changes.
// The writer never waits for the GUI and only publishes complete blocks.
class SpectrumTap {
    static constexpr std::size_t capacity=524288,mask=capacity-1;
    struct Frame{std::atomic<float> l{0},r{0};};
    std::unique_ptr<Frame[]> ring=std::make_unique<Frame[]>(capacity);
    std::atomic<std::uint64_t> end{0};
public:
    void clear() {end.store(0,std::memory_order_release);}
    void push(const float* l,const float* r,int n) {
        auto at=end.load(std::memory_order_relaxed);
        for(int i=0;i<n;++i){auto& f=ring[(at+static_cast<unsigned>(i))&mask];f.l.store(l[i],std::memory_order_relaxed);f.r.store(r?r[i]:0.f,std::memory_order_relaxed);}
        end.store(at+static_cast<unsigned>(n),std::memory_order_release);
    }
    std::uint64_t count()const{return end.load(std::memory_order_acquire);}
    static constexpr std::size_t safeHistory=capacity/2;
    bool snapshotAt(std::vector<std::complex<double>>& out,std::uint64_t last) const {
        const std::size_t n=out.size();
        const auto written=count();
        if(last<n||last>written)return false;
        const auto first=last-static_cast<std::uint64_t>(n);
        if(written-first>safeHistory)return false;
        for(std::size_t i=0;i<n;++i){auto& f=ring[(first+i)&mask];out[i]={f.l.load(std::memory_order_relaxed),f.r.load(std::memory_order_relaxed)};}
        return count()-first<=safeHistory;
    }
    bool snapshot(std::vector<std::complex<double>>& out,std::uint64_t& cursor) const {
        const auto last=count();
        if(last==cursor||!snapshotAt(out,last))return false;
        cursor=last;return true;
    }
};
class Spectrum {
    double rate=48000.,windowPower=1.;
    std::vector<std::complex<double>> buffer,twiddle;
    std::vector<double> window,prefix;
    std::vector<std::size_t> reverse;
    std::array<double,spectrumPoints> smooth{},meanPower{};
    std::array<float,spectrumPoints> display{},meanDisplay{};
    std::uint64_t frames=0;
    Chroma chroma{};
    std::uint64_t cursor=0;
    bool initial=true;
    double instantaneousPeak=0.;
    double cumulative(double bin)const {
        bin=std::clamp(bin,0.,static_cast<double>(prefix.size()-1));
        const auto i=static_cast<std::size_t>(bin);
        if(i+1>=prefix.size())return prefix.back();
        return prefix[i]+(prefix[i+1]-prefix[i])*(bin-i);
    }
public:
    void prepare(double sr) {
        rate=sr;std::size_t n=sr>128000.?131072:sr>64000.?65536:32768;
        buffer.resize(n);twiddle.resize(n/2);window.resize(n);reverse.resize(n);prefix.resize(n/2+1);
        windowPower=0.;cursor=0;initial=true;instantaneousPeak=0.;smooth.fill(0.);display.fill(floorDb);clearAverage();
        for(std::size_t i=0;i<n;++i){window[i]=.5-.5*std::cos(2.*pi*i/n);windowPower+=window[i]*window[i];
            std::size_t r=0,v=i;for(auto k=n;k>1;k>>=1){r=(r<<1)|(v&1);v>>=1;}reverse[i]=r;}
        for(std::size_t i=0;i<n/2;++i)twiddle[i]=std::polar(1.,-2.*pi*i/n);
    }
    void clearAverage()noexcept{meanPower.fill(0.);meanDisplay.fill(floorDb);frames=0;chroma.fill(0.);}
    std::size_t windowSize()const noexcept{return buffer.size();}
    std::uint64_t averageFrames()const noexcept{return frames;}
    const auto& average()const noexcept{return meanDisplay;}
    PinkMatch liveMatch()const{return instantaneousPeak<energy(scoreSilenceDb)?PinkMatch{}:pinkMatch(display,rate);}
    PinkMatch averageMatch()const{return frames?pinkMatch(meanDisplay,rate):PinkMatch{};}
    const auto& pitchClasses()const noexcept{return chroma;}
    bool update(const SpectrumTap& tap) {
        if(buffer.empty()||!tap.snapshot(buffer,cursor))return false;
        return calculate(false);
    }
    bool updateAt(const SpectrumTap& tap,std::uint64_t end,bool accumulate=true){
        if(buffer.empty()||!tap.snapshotAt(buffer,end))return false;
        cursor=end;return calculate(accumulate);
    }
private:
    bool calculate(bool accumulate) {
        const auto n=buffer.size();for(std::size_t i=0;i<n;++i)buffer[i]*=window[i];
        for(std::size_t i=0;i<n;++i)if(reverse[i]>i)std::swap(buffer[i],buffer[reverse[i]]);
        for(std::size_t len=2;len<=n;len*=2)
            for(std::size_t i=0;i<n;i+=len)
                for(std::size_t j=0;j<len/2;++j){
                    auto u=buffer[i+j],v=buffer[i+j+len/2]*twiddle[j*n/len];
                    buffer[i+j]=u+v;buffer[i+j+len/2]=u-v;
                }
        // Packed stereo FFT: the conjugate-bin pair sums L and R powers.
        // One-sided per-bin energy, corrected for Hann RMS and FFT size.
        prefix[0]=0.;
        for(std::size_t k=1;k<n/2;++k)
            prefix[k]=prefix[k-1]+(std::norm(buffer[k])+std::norm(buffer[n-k]))/(n*windowPower);
        prefix[n/2]=prefix[n/2-1];
        const double binHz=rate/n;
        if(accumulate)++frames;
        instantaneousPeak=0.;
        for(std::size_t i=0;i<display.size();++i) {
            const double hz=freqAt(static_cast<double>(i)/(spectrumPoints-1));
            if(hz>=rate*.49){display[i]=floorDb;continue;}
            // 1/6-octave fractional integration, at least two FFT bins.
            const double lo=std::max(binHz*.5,std::min(hz/std::exp2(1./12),hz-binHz));
            const double hi=std::min(rate*.499,std::max(hz*std::exp2(1./12),hz+binHz));
            const double e=std::max(0.,cumulative(hi/binHz-.5)-cumulative(lo/binHz-.5))/std::log2(hi/lo);
            instantaneousPeak=std::max(instantaneousPeak,e);
            smooth[i]=initial?e:smooth[i]+.16*(e-smooth[i]);
            display[i]=db(smooth[i]);
            // Average linear octave power, never averaged logarithms or the
            // already-smoothed display. Constant hop size weights elapsed time.
            if(accumulate){meanPower[i]+=(e-meanPower[i])/static_cast<double>(frames);meanDisplay[i]=db(meanPower[i]);}
        }
        if(accumulate)extractChroma(binHz);
        initial=false;
        return true;
    }
    void extractChroma(double binHz){
        chroma.fill(0.);
        const auto n=buffer.size();
        const auto power=[&](std::size_t k){return std::norm(buffer[k])+std::norm(buffer[n-k]);};
        const auto first=std::max<std::size_t>(4,static_cast<std::size_t>(std::ceil(55./binHz)));
        const auto last=std::min(n/2-4,static_cast<std::size_t>(2200./binHz));
        if(last<=first||prefix.back()<1.e-12)return;
        double maxPower=0.;
        for(std::size_t k=first;k<=last;++k)maxPower=std::max(maxPower,power(k));
        if(maxPower<1.e-12)return;
        for(std::size_t k=first;k<last;++k){
            const double p=power(k),lo=power(k-1),hi=power(k+1);
            // Reject very quiet or diffuse peaks; interpolate log power for
            // sub-bin pitch accuracy and down-weight upper harmonics.
            if(p<maxPower*.00025||p<lo||p<=hi||p<power(k-3)+power(k+3))continue;
            const double a=std::log(std::max(lo,1.e-30)),b=std::log(p),c=std::log(std::max(hi,1.e-30));
            const double denom=a-2.*b+c;
            const double offset=std::abs(denom)>1.e-12?std::clamp(.5*(a-c)/denom,-.5,.5):0.;
            const double f=(static_cast<double>(k)+offset)*binHz;
            const double midi=69.+12.*std::log2(f/440.);
            const int note=static_cast<int>(std::lround(midi));
            const double detune=std::abs(midi-note);
            if(detune>.42)continue;
            const double weight=std::sqrt(p/maxPower)*std::pow(110./f,.28)*(1.-1.5*detune);
            chroma[static_cast<std::size_t>((note%12+12)%12)]+=weight;
        }
    }
public:
    const auto& values()const{return display;}
};
} // namespace yodo
