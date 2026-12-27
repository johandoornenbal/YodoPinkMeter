#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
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
    bool snapshot(std::vector<std::complex<double>>& out,std::uint64_t& cursor) const {
        // On Apple Clang, uint64_t and size_t are distinct unsigned types.
        const std::uint64_t last=count();
        const std::size_t n=out.size();
        if(last<n || last==cursor)return false;
        const auto first=last-static_cast<std::uint64_t>(n);
        for(std::size_t i=0;i<n;++i){auto& f=ring[(first+i)&mask];out[i]={f.l.load(std::memory_order_relaxed),f.r.load(std::memory_order_relaxed)};}
        if(count()-first>capacity/2)return false;
        cursor=last;return true;
    }
};
class Spectrum {
    double rate=48000.,windowPower=1.;
    std::vector<std::complex<double>> buffer,twiddle;
    std::vector<double> window,prefix;
    std::vector<std::size_t> reverse;
    std::array<double,spectrumPoints> smooth{};
    std::array<float,spectrumPoints> display{};
    std::uint64_t cursor=0;
    bool initial=true;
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
        windowPower=0.;cursor=0;initial=true;smooth.fill(0.);display.fill(floorDb);
        for(std::size_t i=0;i<n;++i){window[i]=.5-.5*std::cos(2.*pi*i/n);windowPower+=window[i]*window[i];
            std::size_t r=0,v=i;for(auto k=n;k>1;k>>=1){r=(r<<1)|(v&1);v>>=1;}reverse[i]=r;}
        for(std::size_t i=0;i<n/2;++i)twiddle[i]=std::polar(1.,-2.*pi*i/n);
    }
    bool update(const SpectrumTap& tap) {
        if(buffer.empty()||!tap.snapshot(buffer,cursor))return false;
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
        for(std::size_t i=0;i<display.size();++i) {
            const double hz=freqAt(static_cast<double>(i)/(spectrumPoints-1));
            if(hz>=rate*.49){display[i]=floorDb;continue;}
            // 1/6-octave fractional integration, at least two FFT bins.
            const double lo=std::max(binHz*.5,std::min(hz/std::exp2(1./12),hz-binHz));
            const double hi=std::min(rate*.499,std::max(hz*std::exp2(1./12),hz+binHz));
            const double e=std::max(0.,cumulative(hi/binHz-.5)-cumulative(lo/binHz-.5))/std::log2(hi/lo);
            smooth[i]=initial?e:smooth[i]+.16*(e-smooth[i]);
            display[i]=db(smooth[i]);
        }
        initial=false;
        return true;
    }
    const auto& values()const{return display;}
};
} // namespace yodo
