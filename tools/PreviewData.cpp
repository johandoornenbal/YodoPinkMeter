// Feed the exact metering core with a synthetic stereo analysis signal.
// No musical recording or third-party assets are used.
#include "MeterDSP.h"
#include <fstream>
#include <iostream>
int main(int argc,char** argv){
    if(argc!=2)return 2;
    std::ifstream file(argv[1],std::ios::binary);
    yodo::SpectrumTap tap;yodo::Spectrum spectrum;yodo::Loudness meter;
    spectrum.prepare(48000.);meter.prepare(48000.);
    std::array<float,512> stereo{};std::array<float,256> l{},r{};
    unsigned block=0;
    while(file.read(reinterpret_cast<char*>(stereo.data()),sizeof(stereo))){
        for(int i=0;i<256;++i){l[i]=stereo[i*2];r[i]=stereo[i*2+1];meter.push(l[i],r[i],true);}
        tap.push(l.data(),r.data(),256);if(++block%10==0)spectrum.update(tap);
    }
    spectrum.update(tap);
    std::cout<<"{\"integrated\":"<<meter.integrated()<<",\"momentary\":"<<meter.momentary()<<",\"reference\":"<<yodo::matchedReference(meter.integrated(),48000.)<<",\"spectrum\":[";
    bool first=true;for(auto v:spectrum.values()){if(!first)std::cout<<",";std::cout<<v;first=false;}std::cout<<"]}\n";
}
