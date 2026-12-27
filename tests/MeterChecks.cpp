#include "PlaybackAnalysis.h"
#include <iostream>
#include <stdexcept>
#include <random>
#include <numeric>
using namespace yodo;
void check(bool value,const char* msg){if(!value)throw std::runtime_error(msg);}
double rms(const std::vector<float>& x,int offset=0){
    double p=0;for(size_t i=offset;i<x.size();++i)p+=x[i]*x[i];return std::sqrt(p/(x.size()-offset));
}
struct Pink {
    std::mt19937 rng{12345};std::uniform_real_distribution<double> white{-1.,1.};
    std::array<double,7> b{};
    float tick(){
        double w=white(rng);
        b[0]=.99886*b[0]+w*.0555179;b[1]=.99332*b[1]+w*.0750759;
        b[2]=.96900*b[2]+w*.1538520;b[3]=.86650*b[3]+w*.3104856;
        b[4]=.55000*b[4]+w*.5329522;b[5]=-.7616*b[5]-w*.0168980;
        double out=b[0]+b[1]+b[2]+b[3]+b[4]+b[5]+b[6]+w*.5362;
        b[6]=w*.115926;return static_cast<float>(out*.04);
    }
};
static void scoreChecks(){
    std::array<float,spectrumPoints> flat{};
    flat.fill(-30.f);
    auto match=pinkMatch(flat,48000.);
    check(match.valid()&&match.score>99.99f,"Ideal pink match");
    flat.fill(-50.f);
    check(pinkMatch(flat,48000.).score>99.99f,"Flat score independent of level");
    flat.fill(floorDb);
    check(!pinkMatch(flat,48000.).valid(),"Silence has no score");
    check(pinkImportance(30.)<pinkImportance(100.)&&pinkImportance(100.)<pinkImportance(1000.),"Bass importance taper");
    check(pinkImportance(18000.)<pinkImportance(8000.)&&pinkImportance(8000.)<pinkImportance(3000.),"Treble importance taper");
    const auto bump=[](double center,float amount){
        std::array<float,spectrumPoints> v{};
        for(std::size_t i=0;i<v.size();++i){
            const auto hz=freqAt(static_cast<double>(i)/(spectrumPoints-1));
            const double distance=std::log2(hz/center);
            v[i]=-35.f+amount*static_cast<float>(std::exp(-.5*distance*distance/.24/.24));
        }
        return v;
    };
    const auto mid=pinkMatch(bump(2500.,12.f),48000.);
    const auto low=pinkMatch(bump(40.,12.f),48000.);
    const auto high=pinkMatch(bump(15000.,12.f),48000.);
    check(mid.score<low.score&&mid.score<high.score,"Same midrange deviation counts more than extremes");
    check(pinkMatch(bump(2500.,3.f),48000.).score>mid.score,"Larger deviation lowers score");
    check(pinkMatch(bump(2500.,-12.f),48000.).score<99.f,"Midrange cut lowers score");
    auto raised=bump(2500.,12.f);for(auto& x:raised)x+=18.f;
    check(std::abs(pinkMatch(raised,48000.).score-mid.score)<.001f,"Shaped score independent of level");
    flat.fill(-35.f);
    for(std::size_t i=0;i<flat.size();++i)
        if(freqAt(static_cast<double>(i)/(spectrumPoints-1))>16000.*.49)flat[i]=floorDb;
    check(pinkMatch(flat,16000.).score>99.99f,"Unavailable high frequencies ignored");
    // A flat white-noise density rises by 3.01 dB/oct in the compensated graph.
    for(std::size_t i=0;i<flat.size();++i)flat[i]=-50.f+static_cast<float>(10.*std::log10(freqAt(static_cast<double>(i)/(spectrumPoints-1))/20.));
    const auto white=pinkMatch(flat,48000.);
    check(white.score<65.f,"White-noise slope should not score like pink");
    // Independent piecewise roll-off models with a broad acoustic balance.
    // This is a synthetic spectrum, not a stored reference recording.
    std::array<float,spectrumPoints> acoustic{},moderate{},muddy{},harsh{},hollow{},dull{};
    for(std::size_t i=0;i<acoustic.size();++i){
        const auto f=freqAt(static_cast<double>(i)/(spectrumPoints-1));
        const double roll=-12.*std::max(0.,std::log2(100./f))
                          -6.*std::max(0.,std::log2(f/1000.))
                          -24.*std::max(0.,std::log2(f/14000.));
        acoustic[i]=static_cast<float>(-30.+roll);
        moderate[i]=static_cast<float>(-30.+roll*.5);
        const double d=std::log2(f/2500.);
        muddy[i]=acoustic[i]+static_cast<float>(15./(1.+std::pow(f/250.,4.)));
        harsh[i]=acoustic[i]+static_cast<float>(12.*std::exp(-.5*d*d/.4/.4));
        hollow[i]=acoustic[i]-static_cast<float>(15.*std::exp(-.5*d*d/.6/.6));
        dull[i]=acoustic[i]-static_cast<float>(6.*std::max(0.,std::log2(f/1000.)));
    }
    const auto warm=pinkMatch(acoustic,48000.);
    check(warm.score>95.f&&pinkMatch(moderate,48000.).score>95.f,"Natural acoustic and intermediate roll-off");
    check(pinkMatch(muddy,48000.).score<warm.score-15.f,"Strong bass buildup");
    check(pinkMatch(harsh,48000.).score<warm.score-10.f,"Strong harsh peak");
    check(pinkMatch(hollow,48000.).score<warm.score-15.f,"Wide midrange deficit");
    check(pinkMatch(dull,48000.).score<warm.score-30.f,"Excessively dark mix");
    for(auto& v:acoustic)v+=15.f;
    check(std::abs(pinkMatch(acoustic,48000.).score-warm.score)<.001f,"Warm score independent of gain");
    std::cout<<"Warm/muddy/harsh/hollow/dull "<<warm.score<<"/"<<pinkMatch(muddy,48000.).score<<"/"
             <<pinkMatch(harsh,48000.).score<<"/"<<pinkMatch(hollow,48000.).score<<"/"<<pinkMatch(dull,48000.).score<<'\n';
    std::cout<<"Score checks: 12 dB bumps at low/mid/high "<<low.score<<"/"<<mid.score<<"/"<<high.score
             <<"; white noise slope "<<white.score<<'\n';
}
static void playbackChecks(){
    TransportClock clock;
    clock.observe(true,1000,1234);const auto a=clock.view();
    check(a.active(1001)&&a.start==1234,"Playback start");
    clock.observe(true,1100,5678);check(clock.view().epoch==a.epoch,"Continuous playback epoch");
    clock.observe(false,1200,9000);check(!clock.view().active(1200),"Explicit transport stop");
    clock.observe(true,1300,10000);const auto b=clock.view();
    check(b.start==10000&&b.epoch!=a.epoch,"New playback start");
    check(!b.active(1300+transportTimeoutMs+1),"No callback stop watchdog");
    clock.observe(true,2300,14000);check(clock.view().start==14000,"Resume after callback gap");

    SpectrumTap tap;Spectrum spectrum;spectrum.prepare(48000.);
    std::vector<float> signal(spectrum.windowSize());
    for(std::size_t i=0;i<signal.size();++i)signal[i]=static_cast<float>(.1*std::sin(2*pi*1000*i/48000.));
    tap.push(signal.data(),nullptr,static_cast<int>(signal.size()));
    check(spectrum.updateAt(tap,tap.count()),"First average frame");
    check(spectrum.liveMatch().valid()&&spectrum.liveMatch().score<25.f,"A sine is not pink");
    check(spectrum.averageMatch().valid(),"Average score present");
    const auto first=spectrum.average();
    const auto peak=static_cast<std::size_t>(std::distance(first.begin(),std::max_element(first.begin(),first.end())));
    for(auto& x:signal)x*=2;
    tap.push(signal.data(),nullptr,static_cast<int>(signal.size()));
    check(spectrum.updateAt(tap,tap.count()),"Second average frame");
    check(spectrum.averageFrames()==2,"Average frame count");
    check(std::abs(spectrum.average()[peak]-first[peak]-10.*std::log10(2.5))<.035,"Average must be linear power");
    spectrum.clearAverage();check(spectrum.averageFrames()==0&&spectrum.average()[peak]==floorDb,"Average reset");
    check(!spectrum.averageMatch().valid(),"Average score reset");
    std::fill(signal.begin(),signal.end(),0.f);
    tap.push(signal.data(),nullptr,static_cast<int>(signal.size()));
    check(spectrum.updateAt(tap,tap.count(),false)&&!spectrum.liveMatch().valid(),"Silent frame hides live score despite smoothing");
    for(std::size_t i=0;i<signal.size();++i)signal[i]=static_cast<float>(.1*std::sin(2*pi*1000*i/48000.));
    check(!spectrum.updateAt(tap,tap.count()+1),"Cannot analyse future samples");

    // Worker is running without an editor. Stop/start control comes from
    // the same transport clock used by the processor.
    SpectrumTap song;TransportClock host;std::atomic<double> rate{48000.};
    PlaybackAnalysis worker(song,host,rate);
    host.observe(true,analysisNowMs(),song.count());
    for(int i=0;i<5;++i)song.push(signal.data(),nullptr,static_cast<int>(signal.size()));
    auto waitFor=[&](auto predicate,bool sustain){
        for(int i=0;i<150;++i){
            if(predicate(worker.read()))return true;
            if(sustain)host.observe(true,analysisNowMs(),song.count());
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }return false;
    };
    check(waitFor([](const AnalysisView& v){return v.haveAverage&&v.averageScore.valid()&&v.liveScore.valid()&&v.seconds>3.;},true),"Background average catches up without editor");
    host.observe(false,analysisNowMs(),song.count());
    check(waitFor([](const AnalysisView& v){return !v.playing&&!v.haveAverage&&!v.averageScore.valid()&&v.seconds==0.;},false),"Background clears on stop");
    host.observe(true,analysisNowMs(),song.count());
    song.push(signal.data(),nullptr,static_cast<int>(signal.size()));
    check(waitFor([](const AnalysisView& v){return v.haveAverage&&v.averageScore.valid()&&v.seconds<1.;},true),"New playback resets previous average");
    check(waitFor([](const AnalysisView& v){return !v.haveAverage&&!v.averageScore.valid()&&!v.playing;},false),"Background clears after callbacks stop");
}
static void keyChecks(){
    KeyDetector detector;Chroma silence{},uniform{};uniform.fill(1.);
    for(int i=0;i<80;++i){detector.push(silence);detector.push(uniform);}
    check(detector.current().tonic<0,"No key from silent/uniform signal");
    // Technical multi-tone pitch-class mixtures with octave harmonics,
    // transposed to major and minor tonics. Not musical recordings.
    for(int tonic:{0,4,7,9})for(bool minor:{false,true}){
        SpectrumTap tap;Spectrum sp;sp.prepare(48000.);detector.reset();
        const std::array<int,7> offsets=minor?std::array<int,7>{0,2,3,5,7,8,10}:std::array<int,7>{0,2,4,5,7,9,11};
        const std::array<double,7> amplitudes{1.,.34,.66,.42,.8,.29,.26};
        std::array<float,256> l{},r{};
        for(int b=0;b<800;++b){
            for(std::size_t i=0;i<l.size();++i){
                const double t=(b*256.+static_cast<double>(i))/48000.;double sample=0.;
                for(std::size_t j=0;j<7;++j){
                    const double f=noteHz(48+tonic+offsets[j]);
                    sample+=amplitudes[j]*(std::sin(2*pi*f*t+.4*j)+.22*std::sin(4*pi*f*t+.2*j)+.13*std::sin(6*pi*f*t));
                }
                l[i]=r[i]=static_cast<float>(sample*.025);
            }
            tap.push(l.data(),r.data(),static_cast<int>(l.size()));
            if(b%16==0&&sp.updateAt(tap,tap.count()))detector.push(sp.pitchClasses());
        }
        const auto result=detector.current();
        check(result.tonic==tonic&&result.minor==minor,"Major/minor audio key detection");
        std::cout<<"Detected "<<noteNames[static_cast<std::size_t>(tonic)]<<(minor?" minor":" major")<<'\n';
    }
}

int main()try{
    scoreChecks();playbackChecks();keyChecks();
    SoloSelection solo;
    check(solo.effective()==-1,"Initially full mix");
    solo.click(52);check(solo.effective()==52,"Click latches octave");
    solo.release();check(solo.effective()==52,"Mouse release must not clear latch");
    solo.click(76);check(solo.effective()==76,"Click another octave switches solo");
    solo.hold(64);check(solo.effective()==64,"Momentary hold overrides latch");
    solo.release();check(solo.effective()==76,"Release restores prior latch");
    solo.click(76);check(solo.effective()==-1,"Second click clears latch");
    solo.hold(52);solo.release();check(solo.effective()==-1,"Momentary audition still releases");
    solo.click(64);solo.clear();check(solo.effective()==-1,"Close or key reset clears solo");
    for(int key=0;key<12;++key){
        const auto midi=octaveFor(440.,key);
        check(noteHz(midi)<=440.00001&&noteHz(midi+12)>440.,"Key octave range");
        check((midi%12)==key,"Key alignment");
    }
    for(double rate:{44100.,48000.,96000.,192000.}){
        Loudness meter;meter.prepare(rate);
        // 1 kHz mono sine: compare to the analytical K-filter power.
        double amp=.1;
        const double expected=-.691+10.*std::log10(amp*amp*.5*kShelf(rate).power(rate,1000.)*kHighpass(rate).power(rate,1000.));
        for(int i=0;i<static_cast<int>(rate*2);++i)meter.push(static_cast<float>(amp*std::sin(2*pi*1000*i/rate)),0,false);
        check(std::abs(meter.integrated()-expected)<.04,"Mono loudness calibration");
        meter.reset();
        for(int i=0;i<static_cast<int>(rate*2);++i){
            float sample=static_cast<float>(amp*std::sin(2*pi*1000*i/rate));meter.push(sample,sample,true);
        }
        check(std::abs(meter.integrated()-expected-3.0103)<.04,"Stereo BS.1770 channel summation");
        const auto before=meter.integrated();
        for(int i=0;i<static_cast<int>(rate*8);++i)meter.push(0,0,true);
        check(std::abs(meter.integrated()-before)<.6,"Integrated relative/absolute silence gate");
        meter.reset();check(meter.integrated()==floorDb,"Loudness reset");
        Audition audition; audition.prepare(rate);
        auto make=[&](double hz){std::vector<float> x(static_cast<size_t>(rate));for(size_t i=0;i<x.size();++i)x[i]=static_cast<float>(.2*std::sin(2*pi*hz*i/rate));return x;};
        auto in=make(600.),dry=in;audition.process(in.data(),nullptr,static_cast<int>(in.size()),-1);check(in==dry,"Dry path changed");
        // A4 to A5 (440–880 Hz).
        auto pass=make(622.),low=make(55.),high=make(7040.);
        auto run=[&](auto& x){audition.prepare(rate);audition.process(x.data(),nullptr,static_cast<int>(x.size()),69);return rms(x,static_cast<int>(rate*.25));};
        const auto p=run(pass),l=run(low),h=run(high);
        check(p>.09&&l<p*.001&&h<p*.001,"Octave audition rejection");
        auto returned=make(600.),expectedDry=returned;
        audition.process(returned.data(),nullptr,static_cast<int>(returned.size()),-1);
        check(std::equal(returned.begin()+static_cast<int>(rate*.05),returned.end(),expectedDry.begin()+static_cast<int>(rate*.05)),"Release did not restore exact dry");
        std::cout<<rate<<" Hz loudness="<<before<<" LUFS; octave RMS "<<p<<"/"<<l<<"/"<<h<<'\n';
    }
    // A noise-only technical signal validates the display and LUFS reference.
    SpectrumTap tap;Spectrum spectrum;spectrum.prepare(48000.);Loudness meter;meter.prepare(48000.);
    Pink l,r;r.rng.seed(67890);
    std::array<float,256> left{},right{};
    for(int block=0;block<1875;++block){
        for(int i=0;i<256;++i){left[i]=l.tick();right[i]=r.tick();meter.push(left[i],right[i],true);}
        tap.push(left.data(),right.data(),256);
        if(block%12==0)spectrum.updateAt(tap,tap.count());
    }
    const auto& v=spectrum.values();float ref=matchedReference(meter.integrated(),48000.);
    std::array<double,6> oct{};
    for(int o=0;o<6;++o){
        double e=0.;int count=0;for(int i=0;i<spectrumPoints;++i){double f=freqAt(double(i)/(spectrumPoints-1));if(f>=125.*std::exp2(o)&&f<250.*std::exp2(o)){e+=energy(v[i]);++count;}}
        oct[o]=db(e/count);check(std::abs(oct[o]-ref)<3.5,"Pink compensated trace or reference calibration");
    }
    check(spectrum.liveMatch().score>95.f&&spectrum.averageMatch().score>95.f,"Measured pink signal scores close to 100");
    std::cout<<"Pink match live/average "<<spectrum.liveMatch().score<<"/"<<spectrum.averageMatch().score<<'\n';
    std::cout<<"Pink reference "<<ref<<" dB/oct; measured octave means:";
    for(auto x:oct)std::cout<<" "<<x;
    std::cout<<"\nDSP checks passed\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
