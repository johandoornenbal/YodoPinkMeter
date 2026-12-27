#include <JuceHeader.h>
#include "MeterDSP.h"
#include <atomic>
#include <memory>

namespace {
using juce::AudioProcessorValueTreeState;
using juce::Colour;
using juce::String;
constexpr int width=980,height=590;
constexpr int plotX=65,plotY=175,plotW=883,plotH=334;
constexpr float upperDb=0.f,lowerDb=-70.f;
constexpr auto bg=0xff171b1b, panel=0xff222a29, dark=0xff121917,
               pale=0xffeee5cf, accent=0xffdba968, muted=0xffa4ada5, teal=0xff79bfb0;
const juce::Rectangle<int> plot{plotX,plotY,plotW,plotH};
float xFor(double f) {return plotX+plotW*static_cast<float>(yodo::fractionAt(f));}
float yFor(float db) {return plotY+plotH*(upperDb-juce::jlimit(lowerDb,upperDb,db))/(upperDb-lowerDb);}
float dbFor(float y) {return juce::jlimit(lowerDb,upperDb,upperDb-(y-plotY)*(upperDb-lowerDb)/plotH);}
String noteLabel(int midi) {return String(yodo::noteNames[static_cast<std::size_t>((midi%12+12)%12)])+String(midi/12-1);}
String frequency(double f) {return f>=1000.?String(f/1000.,f<10000.?1:0)+"k":String(f,f<100.?1:0);}
AudioProcessorValueTreeState::ParameterLayout layout() {
    AudioProcessorValueTreeState::ParameterLayout p;
    juce::StringArray keys;for(auto k:yodo::noteNames)keys.add(k);
    p.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"key",1},"Song Key",keys,0));
    p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"autoMatch",1},"LUFS Auto Match",true));
    p.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"reference",1},"Pink Reference",
        juce::NormalisableRange<float>(lowerDb,upperDb,.1f),-30.f,juce::AudioParameterFloatAttributes().withLabel("dB/oct")));
    return p;
}

class Processor final:public juce::AudioProcessor {
public:
    Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
                          .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
        state(*this,nullptr,"YodoPinkMeter",layout()) {}
    const String getName() const override{return "YodoPinkMeter";}
    bool acceptsMidi()const override{return false;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return 0.;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const String getProgramName(int)override{return {};}
    void changeProgramName(int,const String&)override{}
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
    bool isBusesLayoutSupported(const BusesLayout& l)const override{
        auto in=l.getMainInputChannelSet(),out=l.getMainOutputChannelSet();
        return in==out&&(in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo());
    }
    void prepareToPlay(double rate,int)override{
        audition.prepare(rate);loudness.prepare(rate);tap.clear();
        integrated.store(yodo::floorDb);momentary.store(yodo::floorDb);
        solo.store(-1);
        correction.store(static_cast<float>(yodo::pinkCorrection(rate)));
        sampleRate.store(rate);
        generation.fetch_add(1);
    }
    void releaseResources()override{solo.store(-1);}
    void processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer& midi)override{
        juce::ScopedNoDenormals noDenormals;midi.clear();
        const int n=audio.getNumSamples();if(!n||audio.getNumChannels()==0)return;
        if(resetRequested.exchange(false))loudness.reset();
        auto* l=audio.getWritePointer(0);auto* r=audio.getNumChannels()>1?audio.getWritePointer(1):nullptr;
        // Meter the unmodified track even while an octave is auditioned.
        tap.push(l,r,n);
        for(int i=0;i<n;++i)loudness.push(l[i],r?r[i]:0.f,r!=nullptr);
        integrated.store(loudness.integrated(),std::memory_order_relaxed);
        momentary.store(loudness.momentary(),std::memory_order_relaxed);
        audition.process(l,r,n,solo.load(std::memory_order_relaxed));
    }
    void getStateInformation(juce::MemoryBlock& block)override{
        if(auto xml=state.copyState().createXml())copyXmlToBinary(*xml,block);
    }
    void setStateInformation(const void* data,int bytes)override{
        if(auto xml=getXmlFromBinary(data,bytes);xml&&xml->hasTagName(state.state.getType()))
            state.replaceState(juce::ValueTree::fromXml(*xml));
        solo.store(-1);
    }
    AudioProcessorValueTreeState state;
    yodo::SpectrumTap tap;
    std::atomic<float> integrated{yodo::floorDb},momentary{yodo::floorDb},correction{14.f};
    std::atomic<double> sampleRate{48000.};
    std::atomic<unsigned> generation{0};
    std::atomic<int> solo{-1};
    std::atomic<bool> resetRequested{false};
private:
    yodo::Loudness loudness;
    yodo::Audition audition;
};

class Look final:public juce::LookAndFeel_V4{
public:
    Look(){
        setColour(juce::ComboBox::backgroundColourId,Colour(bg));
        setColour(juce::ComboBox::outlineColourId,Colour(0xff69766c));
        setColour(juce::ComboBox::textColourId,Colour(pale));
        setColour(juce::ComboBox::arrowColourId,Colour(accent));
        setColour(juce::PopupMenu::backgroundColourId,Colour(bg));
        setColour(juce::PopupMenu::textColourId,Colour(pale));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,Colour(0xff45564f));
        setColour(juce::TextButton::buttonColourId,Colour(0xff31403a));
        setColour(juce::TextButton::buttonOnColourId,Colour(teal));
        setColour(juce::TextButton::textColourOffId,Colour(pale));
        setColour(juce::TextButton::textColourOnId,Colour(bg));
    }
};

class Editor final:public juce::AudioProcessorEditor,private juce::Timer {
public:
    explicit Editor(Processor& p):AudioProcessorEditor(p),proc(p){
        setLookAndFeel(&look);
        key.setComponentID("key");
        for(std::size_t i=0;i<yodo::noteNames.size();++i)key.addItem(yodo::noteNames[i],static_cast<int>(i)+1);
        key.setTooltip("Song tonic. Octave boundaries follow this note; major/minor does not change them.");
        addAndMakeVisible(key);
        keyAttach=std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(proc.state,"key",key);
        key.onChange=[this]{clearSolo();hovered=-1;repaint();};
        match.setComponentID("autoMatch");match.setClickingTogglesState(true);
        match.setTooltip("Match the ideal pink reference to measured integrated LUFS.");
        addAndMakeVisible(match);
        matchAttach=std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(proc.state,"autoMatch",match);
        match.onClick=[this]{repaint();};
        reset.setComponentID("resetLoudness");
        reset.setTooltip("Reset integrated loudness; then play the song or section to measure.");
        reset.onClick=[this]{proc.resetRequested.store(true);proc.integrated.store(yodo::floorDb);proc.momentary.store(yodo::floorDb);repaint();};
        addAndMakeVisible(reset);
        setSize(width,height);
        startTimerHz(18);
    }
    ~Editor()override{
        stopTimer();finishDrag();clearSolo();setLookAndFeel(nullptr);
    }
    void resized()override{
        key.setBounds(86,108,112,30);
        match.setBounds(224,108,154,30);
        reset.setBounds(389,108,96,30);
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(Colour(bg));
        g.setColour(Colour(0xff303b35));g.fillRoundedRectangle(14,14,width-28,height-28,12.f);
        g.setColour(Colour(panel));g.fillRoundedRectangle(16,16,width-32,height-32,11.f);
        g.setColour(Colour(teal));g.fillRoundedRectangle(31,28,4,43,2.f);
        label(g,"Yodo PinkMeter",46,24,370,39,30.f,pale,true,juce::Justification::centredLeft);
        label(g,"PINK-COMPENSATED SPECTRUM",48,64,400,17,12.f,muted,true,juce::Justification::centredLeft);
        metric(g,568,"INTEGRATED",proc.integrated.load(),"LUFS");
        metric(g,758,"MOMENTARY",proc.momentary.load(),"LUFS");
        g.setColour(Colour(0xff405048));g.drawHorizontalLine(91,31.f,949.f);
        label(g,"KEY",35,108,44,30,12.f,muted,true,juce::Justification::centredLeft);
        bool autoOn=proc.state.getRawParameterValue("autoMatch")->load()>.5f;
        const float ref=reference();
        label(g,autoOn?"PINK REFERENCE • AUTO":"PINK REFERENCE • MANUAL",510,101,438,18,11.f,muted,true,juce::Justification::centredRight);
        label(g,String(ref,1)+" dB/oct",510,119,438,27,22.f,accent,true,juce::Justification::centredRight);
        drawPlot(g,ref);
        g.setColour(Colour(0xff405048));g.drawHorizontalLine(540,31.f,949.f);
        const auto active=proc.solo.load();
        if(active>=0) {
            const bool temporary=selection.held>=0;
            label(g,String(temporary?"AUDITION  ":"SOLO  ")+noteLabel(active)+"–"+noteLabel(active+12),35,548,410,27,14.f,accent,true,juce::Justification::centredLeft);
            const String hint=temporary?(selection.latched>=0?"Release to return to solo":"Release to hear full mix"):
                "Click headphones again to clear  •  Click another to switch";
            label(g,hint,425,548,522,27,12.f,muted,false,juce::Justification::centredRight);
        } else {
            label(g,"Hover an octave  •  Click headphones to solo",35,548,540,27,13.f,pale,false,juce::Justification::centredLeft);
            label(g,"Drag gold line to match level",570,548,377,27,12.f,muted,false,juce::Justification::centredRight);
        }
    }
    void mouseEnter(const juce::MouseEvent& e)override{updateHover(e.position);repaint();}
    void mouseMove(const juce::MouseEvent& e)override{
        updateHover(e.position);repaint();
    }
    void mouseDown(const juce::MouseEvent& e)override{
        if(!plot.contains(e.getPosition())||!e.mods.isLeftButtonDown())return;
        syncSoloReset();
        updateHover(e.position);
        if(const int hit=headphoneAt(e.position);hit>=0){
            selection.click(hit);holdGesture=false;publishSolo();
        }else if(std::abs(e.position.y-yFor(reference()))<=9.f){
            auto* p=proc.state.getParameter("reference");
            p->beginChangeGesture();dragging=true;
            // Keep the automatically matched level when switching to manual.
            setManual(reference());
            auto* a=proc.state.getParameter("autoMatch");
            a->beginChangeGesture();a->setValueNotifyingHost(0.f);a->endChangeGesture();
            setManual(dbFor(e.position.y));
        }else{
            holdGesture=true;selection.hold(bandAt(e.position));publishSolo();
        }
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e)override{
        if(dragging){setManual(dbFor(e.position.y));repaint();}
        else if(holdGesture){
            hovered=bandAt(e.position);selection.hold(hovered);publishSolo();repaint();
        }
    }
    void mouseUp(const juce::MouseEvent& e)override{
        finishDrag();syncSoloReset();releaseHold();updateHover(e.position);repaint();
    }
    void mouseExit(const juce::MouseEvent&)override{
        hovered=-1;
        if(!dragging&&holdGesture){selection.release();publishSolo();}
        setMouseCursor(juce::MouseCursor::NormalCursor);repaint();
    }
    void visibilityChanged()override{if(!isVisible()){finishDrag();clearSolo();hovered=-1;}}
private:
    float reference()const{
        const float manual=proc.state.getRawParameterValue("reference")->load();
        const float lu=proc.integrated.load();
        if(proc.state.getRawParameterValue("autoMatch")->load()>.5f&&lu>yodo::floorDb+.1f)
            return juce::jlimit(lowerDb,upperDb,lu-proc.correction.load());
        return manual;
    }
    void setManual(float value){auto* p=proc.state.getParameter("reference");p->setValueNotifyingHost(p->convertTo0to1(value));}
    void finishDrag(){if(dragging){proc.state.getParameter("reference")->endChangeGesture();dragging=false;}}
    void syncSoloReset(){
        if(proc.solo.load()!=selection.effective()){selection.clear();holdGesture=false;}
    }
    void publishSolo(){proc.solo.store(selection.effective(),std::memory_order_relaxed);}
    void clearSolo(){selection.clear();holdGesture=false;publishSolo();}
    void releaseHold(){selection.release();holdGesture=false;publishSolo();}
    int bandAt(juce::Point<float> point)const{
        if(!plot.toFloat().contains(point))return -1;
        const double hz=yodo::freqAt((point.x-plotX)/plotW);
        if(hz>=proc.sampleRate.load()*.49)return -1;
        return yodo::octaveFor(hz,static_cast<int>(proc.state.getRawParameterValue("key")->load()));
    }
    juce::Rectangle<float> headphoneBounds(int midi)const{
        const float a=xFor(std::max(yodo::minHz,yodo::noteHz(midi)));
        const float b=xFor(std::min(yodo::maxHz,yodo::noteHz(midi+12)));
        constexpr float size=26.f;
        const float cx=juce::jlimit(plotX+size*.5f+2.f,plotX+plotW-size*.5f-2.f,(a+b)*.5f);
        return {cx-size*.5f,plotY+8.f,size,size};
    }
    int headphoneAt(juce::Point<float> point)const{
        // Hovered button takes priority if a clipped edge band's control
        // extends slightly into the adjacent octave.
        if(hovered>=0&&headphoneBounds(hovered).contains(point))return hovered;
        if(selection.latched>=0&&headphoneBounds(selection.latched).contains(point))return selection.latched;
        return -1;
    }
    void updateHover(juce::Point<float> point){
        // Keep the headphone reachable when a very narrow outer band
        // needs its button clamped just inside the plot.
        const int hit=headphoneAt(point);
        hovered=hit>=0?hit:bandAt(point);
        if(headphoneAt(point)>=0)setMouseCursor(juce::MouseCursor::PointingHandCursor);
        else if(plot.toFloat().contains(point)&&std::abs(point.y-yFor(reference()))<=9.f)
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        else setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    void drawHeadphone(juce::Graphics& g,int midi,bool latched)const{
        const auto bounds=headphoneBounds(midi);
        g.setColour(Colour(latched?accent:dark));g.fillRoundedRectangle(bounds,6.f);
        g.setColour(Colour(latched?accent:teal));g.drawRoundedRectangle(bounds,6.f,1.f);
        g.setColour(Colour(latched?dark:teal));
        const float x=bounds.getCentreX(),y=bounds.getCentreY();
        juce::Path band;
        band.startNewSubPath(x-7.f,y+3.f);
        band.lineTo(x-7.f,y-1.f);
        band.cubicTo(x-7.f,y-9.5f,x+7.f,y-9.5f,x+7.f,y-1.f);
        band.lineTo(x+7.f,y+3.f);
        g.strokePath(band,juce::PathStrokeType(1.7f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        g.fillRoundedRectangle(x-8.5f,y,4.5f,8.f,1.8f);
        g.fillRoundedRectangle(x+4.f,y,4.5f,8.f,1.8f);
    }
    static void label(juce::Graphics& g,const String& text,int x,int y,int w,int h,float size,
                      juce::uint32 colour,bool bold=false,juce::Justification j=juce::Justification::centred){
        g.setColour(Colour(colour));g.setFont(juce::FontOptions(size,bold?juce::Font::bold:juce::Font::plain));
        g.drawFittedText(text,x,y,w,h,j,1);
    }
    static void metric(juce::Graphics& g,int x,const char* name,float value,const char* unit){
        g.setColour(Colour(dark));g.fillRoundedRectangle(static_cast<float>(x),27.f,190.f,54.f,7.f);
        label(g,name,x+10,31,168,16,11.f,muted,true,juce::Justification::centredLeft);
        label(g,value<=yodo::floorDb+.1f?"—":String(value,1),x+10,47,105,30,25.f,pale,true,juce::Justification::centredLeft);
        label(g,unit,x+112,48,65,28,12.f,muted,false,juce::Justification::centredRight);
    }
    void drawPlot(juce::Graphics& g,float ref){
        g.setColour(Colour(dark));g.fillRoundedRectangle(31.f,155.f,918.f,382.f,8.f);
        const int k=static_cast<int>(proc.state.getRawParameterValue("key")->load());
        const int start=yodo::octaveFor(yodo::minHz,k),active=proc.solo.load();
        const double nyquist=proc.sampleRate.load()*.49;
        for(int note=start,index=0;yodo::noteHz(note)<yodo::maxHz;note+=12,++index){
            const auto lo=std::max(yodo::minHz,yodo::noteHz(note)),hi=std::min(yodo::maxHz,yodo::noteHz(note+12));
            const float a=xFor(lo),b=xFor(hi);
            g.setColour(Colour(index%2?0xff1a2321:0xff15201d));
            g.fillRect(a,static_cast<float>(plotY),b-a,static_cast<float>(plotH));
            if(note==active){
                g.setColour(Colour(accent).withAlpha(.17f));g.fillRect(a,static_cast<float>(plotY),b-a,static_cast<float>(plotH));
            }else if(note==hovered){
                g.setColour(Colour(teal).withAlpha(.075f));g.fillRect(a,static_cast<float>(plotY),b-a,static_cast<float>(plotH));
            }
            if(index>0){g.setColour(Colour(0xff46574e));g.drawVerticalLine(juce::roundToInt(a),static_cast<float>(plotY),static_cast<float>(plotY+plotH));}
            const int w=juce::roundToInt(b-a);
            if(w>35)label(g,noteLabel(note)+"–"+noteLabel(note+12),juce::roundToInt(a)+1,156,w-2,18,11.f,note==active?accent:muted,true);
            if(index>0&&a>plotX+54.f&&a<plotX+plotW-54.f)label(g,frequency(lo),juce::roundToInt(a)-28,510,56,22,10.5f,muted);
        }
        // dB-per-octave grid; no conventional FFT dB scale is implied.
        for(int d=0;d>=-70;d-=10){
            float y=yFor(static_cast<float>(d));
            g.setColour(Colour(0xff34433d));g.drawHorizontalLine(juce::roundToInt(y),static_cast<float>(plotX),static_cast<float>(plotX+plotW));
            label(g,String(d),32,juce::roundToInt(y)-9,29,18,10.5f,muted,false,juce::Justification::centredRight);
        }
        if(nyquist<yodo::maxHz&&nyquist>yodo::minHz){
            g.setColour(Colour(bg).withAlpha(.8f));g.fillRect(xFor(nyquist),static_cast<float>(plotY),xFor(yodo::maxHz)-xFor(nyquist),static_cast<float>(plotH));
        }
        if(haveSpectrum){
            const auto& v=spectrum.values();juce::Path curve,area;
            for(int i=0;i<yodo::spectrumPoints;++i){
                const float f=static_cast<float>(i)/(yodo::spectrumPoints-1);
                const float x=plotX+plotW*f,y=yFor(v[static_cast<size_t>(i)]);
                if(i==0){curve.startNewSubPath(x,y);area.startNewSubPath(x,y);}
                else {curve.lineTo(x,y);area.lineTo(x,y);}
            }
            area.lineTo(static_cast<float>(plotX+plotW),static_cast<float>(plotY+plotH));
            area.lineTo(static_cast<float>(plotX),static_cast<float>(plotY+plotH));area.closeSubPath();
            g.setGradientFill(juce::ColourGradient(Colour(teal).withAlpha(.23f),0.f,static_cast<float>(plotY),Colour(teal).withAlpha(.025f),0.f,static_cast<float>(plotY+plotH),false));
            g.fillPath(area);g.setColour(Colour(teal));g.strokePath(curve,juce::PathStrokeType(2.f));
        }else label(g,"Play audio to measure the spectrum",plotX,plotY+125,plotW,30,15.f,muted);
        const float y=yFor(ref);
        g.setColour(Colour(accent));g.drawHorizontalLine(juce::roundToInt(y),static_cast<float>(plotX),static_cast<float>(plotX+plotW));
        g.fillEllipse(plotX+plotW-11.f,y-4.f,8.f,8.f);
        g.setColour(Colour(dark));g.fillRoundedRectangle(plotX+8.f,y-21.f,116.f,18.f,4.f);
        label(g,"PINK  "+String(ref,1),plotX+10,juce::roundToInt(y)-21,112,18,11.f,accent,true,juce::Justification::centredLeft);
        label(g,"20 Hz",plotX,510,50,22,10.5f,muted,false,juce::Justification::centredLeft);
        label(g,"20 kHz",plotX+plotW-63,510,63,22,10.5f,muted,false,juce::Justification::centredRight);
        g.setColour(Colour(0xff52635a));g.drawRect(plot.toFloat(),1.f);
        if(selection.latched>=0&&selection.latched!=hovered)drawHeadphone(g,selection.latched,true);
        if(hovered>=0)drawHeadphone(g,hovered,selection.latched==hovered);
    }
    void timerCallback()override{
        const auto generation=proc.generation.load();
        if(generation!=lastGeneration||!prepared){
            spectrum.prepare(proc.sampleRate.load());lastGeneration=generation;prepared=true;haveSpectrum=false;
        }
        if(spectrum.update(proc.tap))haveSpectrum=true;
        // Processor resets (session restore/reprepare) must never resurrect
        // an old latch. Losing mouse-up only releases temporary holds.
        syncSoloReset();
        if(holdGesture&&!juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())releaseHold();
        repaint();
    }
    Processor& proc;Look look;
    juce::ComboBox key;
    juce::TextButton match{"AUTO MATCH"},reset{"RESET LUFS"};
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> keyAttach;
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> matchAttach;
    yodo::Spectrum spectrum;
    yodo::SoloSelection selection;
    int hovered=-1;
    unsigned lastGeneration=0;bool prepared=false,dragging=false,haveSpectrum=false,holdGesture=false;
};
juce::AudioProcessorEditor* Processor::createEditor(){return new Editor(*this);}
} // namespace
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Processor();}
