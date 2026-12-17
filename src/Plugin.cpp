#include <juce_audio_utils/juce_audio_utils.h>
#include "Looper.hpp"
#include <atomic>
#include <memory>

namespace {
enum class Action { Select, Arm, Cancel, Mute, Undo, Clear, Bars, Pad, Panic };
struct Command { Action action{}; int lane{}, value{}; };
struct LaneStatus {
    std::atomic<int> mode{0}, bars{4}, events{0}, pad{-1};
    std::atomic<bool> overflow{false}, undo{false};
    std::atomic<float> phase{0};
};
class Processor final : public juce::AudioProcessor {
    std::unique_ptr<nam::Engine> engine=std::make_unique<nam::Engine>();
    juce::AbstractFifo fifo{128};
    std::array<Command,128> commands{};
    juce::MidiBuffer scratch;
    double sampleRate=48000;
public:
    std::array<LaneStatus,nam::lanes> view{};
    std::atomic<int> selection{0}, numerator{4}, denominator{4};
    std::atomic<float> bpm{120};
    std::atomic<bool> playing{false}, queueFull{false}, outputOverflow{false};
    Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
                                               .withOutput("Output",juce::AudioChannelSet::stereo(),true)) {}
    const juce::String getName() const override{return "NamLooper";}
    bool acceptsMidi() const override{return true;}
    bool producesMidi() const override{return true;}
    bool isMidiEffect() const override{return false;}
    double getTailLengthSeconds() const override{return 0;}
    int getNumPrograms() override{return 1;}
    int getCurrentProgram() override{return 0;}
    void setCurrentProgram(int) override{}
    const juce::String getProgramName(int) override{return {};}
    void changeProgramName(int,const juce::String&) override{}
    bool hasEditor() const override{return true;}
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& b) const override{
        return b.getMainInputChannelSet()==b.getMainOutputChannelSet()&&
            (b.getMainOutputChannelSet()==juce::AudioChannelSet::stereo()||b.getMainOutputChannelSet()==juce::AudioChannelSet::mono());
    }
    void prepareToPlay(double rate,int) override{sampleRate=rate;scratch.ensureSize(1024*1024);}
    void releaseResources() override{}
    bool send(Command c){
        auto w=fifo.write(1);if(w.blockSize1==0){queueFull=true;return false;}
        commands[(size_t)w.startIndex1]=c;queueFull=false;return true;
    }
    void processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer& midi) override{
        juce::ScopedNoDenormals noDenormals;
        const int n=audio.getNumSamples();
        if(n==0)return;
        scratch.clear();
        // Output goes through a pre-reserved buffer; JUCE/host allocation behaviour
        // still requires instrumentation before release.
        int emitted=0;
        auto out=[&](int at,nam::Midi m){
            if(emitted>=60000){outputOverflow=true;return;}
            const std::uint8_t bytes[]={m.status,m.a,m.b};
            auto status=m.status&0xf0;
            scratch.addEvent(bytes,(status==0xc0||status==0xd0)?2:3,juce::jlimit(0,n-1,at));++emitted;
        };
        nam::Clock clock;clock.sampleRate=sampleRate;
        if(auto* head=getPlayHead())if(auto pos=head->getPosition()){
            clock.bpm=pos->getBpm().orFallback(120);
            clock.ppq=pos->getPpqPosition().orFallback(0);
            clock.playing=pos->getIsPlaying()&&pos->getPpqPosition().hasValue();
            if(auto meter=pos->getTimeSignature()){clock.numerator=meter->numerator;clock.denominator=meter->denominator;}
            const auto bar=4.0*clock.numerator/clock.denominator;
            clock.barStart=pos->getPpqPositionOfLastBarStart().orFallback(std::floor(clock.ppq/bar)*bar);
        }
        bpm=(float)clock.bpm;numerator=clock.numerator;denominator=clock.denominator;playing=clock.playing;
        engine->begin(clock,n,out);
        auto apply=[&](Command c){
            switch(c.action){
                case Action::Select:engine->select(c.lane);break;
                case Action::Arm:engine->arm(c.lane);break;
                case Action::Cancel:engine->cancel();break;
                case Action::Mute:engine->mute(c.lane,0,out);break;
                case Action::Undo:engine->undo(c.lane,0,out);break;
                case Action::Clear:engine->clear(c.lane,0,out);break;
                case Action::Bars:engine->setBars(c.lane,c.value);break;
                case Action::Pad:engine->mapPad(c.lane,c.value);break;
                case Action::Panic:engine->panic(0,out);break;
            }
        };
        {auto r=fifo.read(fifo.getNumReady());for(int i=0;i<r.blockSize1;++i)apply(commands[(size_t)(r.startIndex1+i)]);for(int i=0;i<r.blockSize2;++i)apply(commands[(size_t)(r.startIndex2+i)]);}
        auto it=midi.begin(),end=midi.end();
        for(int s=0;s<n;++s){
            engine->at(clock,s,out);
            while(it!=end&&(*it).samplePosition<=s){
                auto e=*it;++it;if(e.numBytes>=2&&e.numBytes<=3)
                    engine->input({e.data[0],e.data[1],(std::uint8_t)(e.numBytes==3?e.data[2]:0)},s,out);
            }
        }
        midi.clear();
        midi.addEvents(scratch,0,n,0);
        selection=engine->selection();
        for(int i=0;i<nam::lanes;++i){
            auto v=engine->view(i);auto& dst=view[i];dst.mode=(int)v.mode;dst.bars=v.bars;dst.events=v.events;dst.overflow=v.overflow;dst.undo=v.undo;dst.phase=(float)v.phase;dst.pad=engine->mappedPad(i);
        }
    }
    // Prototype: use the JUCE callback lock for a consistent state copy.
    // Release gate: replace save-time lock with immutable bounded snapshot.
    void getStateInformation(juce::MemoryBlock& dst) override{
        juce::MemoryOutputStream stream(dst,false);
        const juce::ScopedLock lock(getCallbackLock());
        stream.writeInt(0x4e4c5031);stream.writeInt(1);stream.writeInt(engine->selection());stream.writeInt(engine->getPadChannel());
        for(int i=0;i<nam::lanes;++i){
            auto& take=engine->activeTake(i);
            stream.writeInt(engine->view(i).bars);stream.writeInt(engine->mappedPad(i));stream.writeBool(engine->isMuted(i));
            stream.writeInt64(take.length);stream.writeInt64(take.origin);stream.writeInt(take.count);
            for(int j=0;j<take.count;++j){auto e=take.data[j];stream.writeInt64(e.tick);stream.writeByte((char)e.midi.status);stream.writeByte((char)e.midi.a);stream.writeByte((char)e.midi.b);}
        }
    }
    void setStateInformation(const void* data,int size) override{
        if(size<16||size>4*1024*1024)return;
        juce::MemoryInputStream stream(data,(size_t)size,false);
        if(stream.readInt()!=0x4e4c5031||stream.readInt()!=1)return;
        int selected=stream.readInt(),padCh=stream.readInt();
        if(selected<0||selected>=nam::lanes||padCh<1||padCh>16)return;
        auto next=std::make_unique<nam::Engine>();auto take=std::make_unique<nam::Take>();
        next->select(selected);next->setPadChannel(padCh);
        for(int i=0;i<nam::lanes;++i){
            if(stream.getNumBytesRemaining()<29)return;
            int bars=stream.readInt(),pad=stream.readInt();bool muted=stream.readBool();
            take->length=stream.readInt64();take->origin=stream.readInt64();take->count=stream.readInt();
            if(take->count<0||take->count>nam::capacity||stream.getNumBytesRemaining()<11LL*take->count)return;
            for(int j=0;j<take->count;++j){auto& e=take->data[j];e.tick=stream.readInt64();e.midi.status=(std::uint8_t)stream.readByte();e.midi.a=(std::uint8_t)stream.readByte();e.midi.b=(std::uint8_t)stream.readByte();}
            if(!next->restoreTake(i,*take,bars,pad,muted))return;
        }
        if(!stream.isExhausted())return;
        // Swap off the real-time path, retain old engine until the lock is released.
        {const juce::ScopedLock lock(getCallbackLock());engine.swap(next);fifo.reset();}
    }
};

class Editor final : public juce::AudioProcessorEditor, private juce::Timer {
    Processor& p;
    juce::Label heading, host, hint;
    juce::ComboBox lane;
    juce::Slider bars,pad;
    juce::TextButton rec{"Arm / cancel"},mute{"Mute"},undo{"Undo"},clear{"Clear"},panic{"Panic"};
    bool updating=false;
public:
    explicit Editor(Processor& x):AudioProcessorEditor(x),p(x){
        setSize(760,470);setResizable(true,true);
        heading.setText("NAMLOOPER / MIDI LOOP STATION",juce::dontSendNotification);
        heading.setFont(juce::FontOptions(22.0f));addAndMakeVisible(heading);
        addAndMakeVisible(host);addAndMakeVisible(hint);addAndMakeVisible(lane);
        for(int i=0;i<nam::lanes;++i)lane.addItem("Lane "+juce::String(i+1)+"  /  MIDI "+juce::String(i+1),i+1);
        lane.setSelectedId(1);
        lane.onChange=[this]{if(!updating)p.send({Action::Select,lane.getSelectedId()-1,0});};
        auto setup=[&](juce::Slider& s,double min,double max){s.setSliderStyle(juce::Slider::IncDecButtons);s.setTextBoxStyle(juce::Slider::TextBoxLeft,false,58,28);s.setRange(min,max,1);addAndMakeVisible(s);};
        setup(bars,1,128);setup(pad,-1,127);
        bars.onValueChange=[this]{if(!updating)p.send({Action::Bars,lane.getSelectedId()-1,(int)bars.getValue()});};
        pad.onValueChange=[this]{if(!updating)p.send({Action::Pad,lane.getSelectedId()-1,(int)pad.getValue()});};
        auto bind=[&](juce::TextButton& b,Action a){addAndMakeVisible(b);b.onClick=[this,a]{p.send({a,lane.getSelectedId()-1,0});};};
        bind(rec,Action::Arm);bind(mute,Action::Mute);bind(undo,Action::Undo);bind(clear,Action::Clear);bind(panic,Action::Panic);
        hint.setText("Bars / Pad note (-1 off, channel 16)    |    REAPER controls tempo and meter.",juce::dontSendNotification);
        startTimerHz(30);
    }
    void resized() override{
        auto r=getLocalBounds().reduced(18);
        heading.setBounds(r.removeFromTop(35));host.setBounds(r.removeFromTop(25));r.removeFromTop(10);
        auto line=r.removeFromTop(36);lane.setBounds(line.removeFromLeft(190));line.removeFromLeft(8);bars.setBounds(line.removeFromLeft(115));line.removeFromLeft(8);pad.setBounds(line.removeFromLeft(115));
        hint.setBounds(r.removeFromTop(25));auto row=r.removeFromTop(36);
        for(auto* b:{&rec,&mute,&undo,&clear,&panic}){b->setBounds(row.removeFromLeft(std::min(132,row.getWidth())));row.removeFromLeft(6);}
    }
    void paint(juce::Graphics& g) override{
        g.fillAll(juce::Colour(0xff12151c));auto r=getLocalBounds().reduced(18);r.removeFromTop(185);
        const float w=(float)r.getWidth()/4,h=(float)r.getHeight()/4;
        const char* names[]={"EMPTY","PLAYING","ARMED","RECORDING","MUTED"};
        for(int i=0;i<nam::lanes;++i){
            auto rect=juce::Rectangle<float>(r.getX()+(i%4)*w,r.getY()+(i/4)*h,w,h).reduced(4);
            auto& v=p.view[i];int mode=juce::jlimit(0,4,v.mode.load());
            auto accent=mode==3?juce::Colour(0xfff07282):mode==2?juce::Colour(0xffe8b85d):juce::Colour(0xff7bcbb2);
            g.setColour(juce::Colour(0xff222935));g.fillRoundedRectangle(rect,7);
            if(p.selection.load()==i){g.setColour(accent);g.drawRoundedRectangle(rect,7,2);}
            auto textRect=rect.reduced(8).toNearestInt();
            g.setColour(juce::Colours::white);g.setFont(13.0f);g.drawText("LANE "+juce::String(i+1)+"  "+names[mode],textRect.removeFromTop(20),juce::Justification::centredLeft);
            g.setColour(accent);auto bar=rect.removeFromBottom(5);bar.setWidth(bar.getWidth()*v.phase.load());g.fillRoundedRectangle(bar,2);
            if(v.overflow.load()){g.setColour(juce::Colours::orange);g.drawText("OVERFLOW",textRect,juce::Justification::centredLeft);}
        }
    }
    void mouseDown(const juce::MouseEvent& e) override{
        auto r=getLocalBounds().reduced(18);r.removeFromTop(185);
        if(r.contains(e.getPosition())){int col=(e.x-r.getX())*4/r.getWidth(),row=(e.y-r.getY())*4/r.getHeight();p.send({Action::Select,row*4+col,0});}
    }
    void timerCallback() override{
        updating=true;int i=juce::jlimit(0,nam::lanes-1,p.selection.load());lane.setSelectedId(i+1,juce::dontSendNotification);
        bars.setValue(p.view[i].bars.load(),juce::dontSendNotification);pad.setValue(p.view[i].pad.load(),juce::dontSendNotification);
        auto status=p.playing.load()?"HOST PLAYING":"WAITING FOR REAPER TRANSPORT";
        host.setText(juce::String(status)+"  |  "+juce::String(p.bpm.load(),1)+" BPM  |  "+juce::String(p.numerator.load())+"/"+juce::String(p.denominator.load())+(p.queueFull.load()?"  |  COMMAND QUEUE FULL":"")+(p.outputOverflow.load()?"  |  OUTPUT OVERFLOW":""),juce::dontSendNotification);
        updating=false;repaint();
    }
};
juce::AudioProcessorEditor* Processor::createEditor(){return new Editor(*this);}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Processor();}
