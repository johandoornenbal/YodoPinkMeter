// Feed the exact metering core with an authorised stereo analysis signal.
// Input: interleaved little-endian float32 PCM, followed by optional sample rate.
#include "MeterDSP.h"
#include <fstream>
#include <iostream>
#include <string>
int main(int argc,char** argv){
    if(argc<2||argc>3)return 2;
    const double rate=argc==3?std::stod(argv[2]):48000.;
    if(!std::isfinite(rate)||rate<8000.||rate>384000.)return 2;
    std::ifstream file(argv[1],std::ios::binary);
    yodo::SpectrumTap tap;yodo::Spectrum spectrum;yodo::Loudness meter;yodo::KeyDetector detector;
    if(!file)return 2;
    spectrum.prepare(rate);meter.prepare(rate);
    const auto hop=static_cast<std::uint64_t>(std::lround(rate/12.));
    std::array<float,512> stereo{};std::array<float,256> l{},r{};
    std::uint64_t next=spectrum.windowSize();
    while(file.read(reinterpret_cast<char*>(stereo.data()),sizeof(stereo))){
        for(int i=0;i<256;++i){l[i]=stereo[i*2];r[i]=stereo[i*2+1];meter.push(l[i],r[i],true);}
        tap.push(l.data(),r.data(),256);
        while(tap.count()>=next){if(spectrum.updateAt(tap,next))detector.push(spectrum.pitchClasses());next+=hop;}
    }
    spectrum.update(tap);
    std::cout<<"{\"integrated\":"<<meter.integrated()<<",\"momentary\":"<<meter.momentary()<<",\"reference\":"<<yodo::matchedReference(meter.integrated(),rate)<<",\"spectrum\":[";
    bool first=true;for(auto v:spectrum.values()){if(!first)std::cout<<",";std::cout<<v;first=false;}std::cout<<"],\"average\":[";
    first=true;for(auto v:spectrum.average()){if(!first)std::cout<<",";std::cout<<v;first=false;}
    auto key=detector.current();
    std::cout<<"],\"liveScore\":"<<spectrum.liveMatch().score<<",\"avgScore\":"<<spectrum.averageMatch().score<<",\"tonic\":"<<key.tonic<<",\"minor\":"<<(key.minor?"true":"false")<<",\"seconds\":"<<(next-hop)/rate<<"}\n";
}
