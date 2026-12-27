#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <memory>
#include <iostream>
#include <random>
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
#define REQUIRE(x) do { if(!(x)) {std::cerr<<"Failed: " #x "\n";return 1;} }while(false)
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
    REQUIRE(p&&p->hasEditor()&&p->getLatencySamples()==0);
    REQUIRE(p->getParameters().size()==4);
    auto params=p->getParameters();
    auto* key=dynamic_cast<juce::AudioParameterChoice*>(params[0]);
    REQUIRE(key&&key->choices.size()==12);
    REQUIRE(params[1]->getValue()==1.f&&params[3]->getValue()==1.f);
    p->prepareToPlay(48000.,512);
    juce::AudioBuffer<float> audio(2,512),copy(2,512);
    juce::MidiBuffer midi;
    std::mt19937 rng{2026};std::uniform_real_distribution<float> noise(-.1f,.1f);
    for(int b=0;b<160;++b){
        for(int ch=0;ch<2;++ch)for(int i=0;i<512;++i)audio.setSample(ch,i,noise(rng));
        copy.makeCopyOf(audio);p->processBlock(audio,midi);
        for(int ch=0;ch<2;++ch)for(int i=0;i<512;++i)REQUIRE(audio.getSample(ch,i)==copy.getSample(ch,i));
    }
    params[0]->setValueNotifyingHost(4.f/11.f);params[1]->setValueNotifyingHost(0.f);
    params[2]->setValueNotifyingHost(.6f);params[3]->setValueNotifyingHost(0.f);
    juce::MemoryBlock state;p->getStateInformation(state);
    params[0]->setValueNotifyingHost(0.f);params[1]->setValueNotifyingHost(1.f);params[2]->setValueNotifyingHost(0.f);params[3]->setValueNotifyingHost(1.f);
    p->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    REQUIRE(key->getIndex()==4&&params[3]->getValue()==0.f&&params[1]->getValue()==0.f&&std::abs(params[2]->getValue()-.6f)<.002f);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
    REQUIRE(editor&&editor->getWidth()==980&&editor->getHeight()==590);
    auto* selector=dynamic_cast<juce::ComboBox*>(editor->findChildWithID("key"));
    REQUIRE(selector&&selector->getSelectedId()==5);
    auto* match=dynamic_cast<juce::Button*>(editor->findChildWithID("autoMatch"));
    REQUIRE(match&&!match->getToggleState());
    selector->setSelectedId(10,juce::sendNotificationSync);
    REQUIRE(key->getIndex()==9&&params[3]->getValue()==0.f);
    selector->setSelectedId(13,juce::sendNotificationSync);
    REQUIRE(params[3]->getValue()==1.f);
    selector->setSelectedId(5,juce::sendNotificationSync);
    REQUIRE(key->getIndex()==4&&params[3]->getValue()==0.f);
    editor->setSize(1470,885);
    REQUIRE(editor->getWidth()==1470&&editor->getHeight()==885);
    REQUIRE(selector->getBounds().getX()==129);
    editor->setSize(980,590);
    match->setToggleState(true,juce::sendNotificationSync);
    REQUIRE(params[1]->getValue()==1.f);
    if(argc==2){
        auto image=editor->createComponentSnapshot(editor->getLocalBounds(),true,2.f);
        juce::FileOutputStream stream(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
        REQUIRE(stream.openedOk()&&stream.setPosition(0)&&stream.truncate().wasOk());
        REQUIRE(juce::PNGImageFormat().writeImageToStream(image,stream));
    }
    p->releaseResources();
    std::cout<<"Plugin checks passed\n";
}
