#include "MeterDSP.h"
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
int main()try{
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
        if(block%12==0)spectrum.update(tap);
    }
    const auto& v=spectrum.values();float ref=matchedReference(meter.integrated(),48000.);
    std::array<double,6> oct{};
    for(int o=0;o<6;++o){
        double e=0.;int count=0;for(int i=0;i<spectrumPoints;++i){double f=freqAt(double(i)/(spectrumPoints-1));if(f>=125.*std::exp2(o)&&f<250.*std::exp2(o)){e+=energy(v[i]);++count;}}
        oct[o]=db(e/count);check(std::abs(oct[o]-ref)<3.5,"Pink compensated trace or reference calibration");
    }
    std::cout<<"Pink reference "<<ref<<" dB/oct; measured octave means:";
    for(auto x:oct)std::cout<<" "<<x;
    std::cout<<"\nDSP checks passed\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
