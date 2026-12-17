#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace nam {
using Tick=std::int64_t;
constexpr Tick tpq=9600;
constexpr int lanes=16, capacity=8192;
enum class Mode:unsigned char { Empty, Playing, Armed, Recording, Muted };
struct Midi { std::uint8_t status{}, a{}, b{}; };
struct Event { Tick tick{}; Midi midi{}; };
struct Take {
    std::array<Event,capacity> data{};
    int count=0; Tick length=0, origin=0;
};
struct Lane {
    std::array<Take,3> takes{};
    int active=0, staging=1, undo=2, bars=4, cursor=0;
    Mode mode=Mode::Empty; bool hasUndo=false, overflow=false, muted=false;
    Tick start=0, stop=0, cycle=-1;
    std::array<bool,128> live{}, loop{}, captured{};
    bool livePedal=false, loopPedal=false, capturedPedal=false;
};
struct Clock {
    double ppq=0, bpm=120, sampleRate=48000, barStart=0;
    int numerator=4, denominator=4; bool playing=false;
};
struct View { Mode mode; int bars, events; bool overflow, undo; double phase; };
class Engine {
    std::array<Lane,lanes> track{};
    std::array<std::array<int,128>,16> owner{};
    std::array<int,16> pedalOwner{};
    int selected=0, recording=-1, padChannel=16;
    std::array<int,lanes> pad{};
    bool running=false;
    int meterN=4,meterD=4;
    double expected=0;
    Tick tick=0, bar=4*tpq, barOrigin=0;
    static Tick toTick(double q){return static_cast<Tick>(std::llround(q*tpq));}
    static Tick mod(Tick a,Tick b){auto r=a%b;return r<0?r+b:r;}
    static bool noteOn(Midi m){return (m.status&0xf0)==0x90 && m.b!=0;}
    static bool noteOff(Midi m){return (m.status&0xf0)==0x80 || ((m.status&0xf0)==0x90 && m.b==0);}
    static bool pedal(Midi m){return (m.status&0xf0)==0xb0 && m.a==64;}
    static Midi channel(Midi m,int i){m.status=(m.status&0xf0)|i;return m;}
    template<class Out> void route(int i,Midi m,bool isLoop,int sample,Out& out){
        auto& l=track[i]; auto& mine=isLoop?l.loop:l.live; auto& other=isLoop?l.live:l.loop;
        if(noteOn(m)){if(!mine[m.a]&&!other[m.a])out(sample,channel(m,i));mine[m.a]=true;}
        else if(noteOff(m)){if(mine[m.a]&&!other[m.a])out(sample,channel(m,i));mine[m.a]=false;}
        else if(pedal(m)){
            bool& p=isLoop?l.loopPedal:l.livePedal;bool q=isLoop?l.livePedal:l.loopPedal;
            bool next=m.b>=64;if(p!=next&&!q)out(sample,channel(m,i));p=next;
        } else out(sample,channel(m,i));
    }
    template<class Out> void flush(int i,bool isLoop,int sample,Out& out){
        auto& l=track[i];auto& notes=isLoop?l.loop:l.live;
        for(int n=0;n<128;++n)if(notes[n])route(i,{0x80,(std::uint8_t)n,0},isLoop,sample,out);
        route(i,{0xb0,64,0},isLoop,sample,out);
        if(isLoop) { // shared channel: reset only when no live notes/pedal are held
            if(!l.livePedal&&std::none_of(l.live.begin(),l.live.end(),[](bool b){return b;})){
                out(sample,channel({0xe0,0,64},i));out(sample,channel({0xb0,1,0},i));
            }
        }
    }
    void restoreMode(Lane& l){l.mode=l.takes[l.active].length?(l.muted?Mode::Muted:Mode::Playing):Mode::Empty;l.cycle=-1;l.cursor=0;}
    void abort(){if(recording<0)return;auto& l=track[recording];l.takes[l.staging].count=0;l.captured.fill(false);l.capturedPedal=false;restoreMode(l);recording=-1;}
    bool append(Lane& l,Tick t,Midi m,bool closing=false){
        auto& a=l.takes[l.staging];if(a.count>=capacity-(closing?0:129))return false;
        a.data[a.count++]={t,m};return true;
    }
    template<class Out> void complete(int i,int sample,Out& out){
        auto& l=track[i];auto& a=l.takes[l.staging];
        // Closing events are encoded at the final tick; flush at wrap covers block rounding.
        for(int n=0;n<128;++n)if(l.captured[n])append(l,a.length-1,{0x80,(std::uint8_t)n,0},true);
        if(l.capturedPedal)append(l,a.length-1,{0xb0,64,0},true);
        flush(i,true,sample,out);
        int old=l.undo;l.undo=l.active;l.active=l.staging;l.staging=old;l.hasUndo=true;
        l.captured.fill(false);l.capturedPedal=false;restoreMode(l);l.cycle=(tick-a.origin)/a.length;l.cursor=0;recording=-1;
    }
public:
    Engine(){for(auto& a:owner)a.fill(-1);
        pedalOwner.fill(-1);pad.fill(-1);}
    int selection() const{return selected;}
    void select(int i){if(i>=0&&i<lanes)selected=i;}
    void setBars(int i,int n){if(i>=0&&i<lanes&&recording!=i)track[i].bars=std::clamp(n,1,128);}
    void mapPad(int i,int note){if(i>=0&&i<lanes)pad[i]=std::clamp(note,-1,127);}
    void setPadChannel(int c){padChannel=std::clamp(c,1,16);}
    void arm(int i){if(i<0||i>=lanes)return;if(recording>=0){bool same=recording==i;abort();if(same)return;}
        selected=i;recording=i;auto& l=track[i];l.overflow=false;l.mode=Mode::Armed;l.start=std::numeric_limits<Tick>::max();
    }
    void cancel(){abort();}
    template<class Out> void mute(int i,int sample,Out& out){
        if(i<0||i>=lanes||recording==i)return;
        auto& l=track[i];l.muted=!l.muted;if(l.muted)flush(i,true,sample,out);restoreMode(l);
    }
    template<class Out> void undo(int i,int sample,Out& out){
        if(i<0||i>=lanes||recording==i)return;
        auto& l=track[i];if(!l.hasUndo)return;
        flush(i,true,sample,out);std::swap(l.active,l.undo);l.hasUndo=false;restoreMode(l);
    }
    template<class Out> void clear(int i,int sample,Out& out){
        if(i<0||i>=lanes)return;
        if(recording==i)abort();
        auto& l=track[i];flush(i,true,sample,out);
        std::swap(l.active,l.undo);l.takes[l.active].length=0;l.takes[l.active].count=0;l.hasUndo=true;restoreMode(l);
    }
    template<class Out> void begin(const Clock& c,int samples,Out& out){
        bool valid=c.playing&&std::isfinite(c.ppq)&&std::isfinite(c.bpm)&&c.bpm>0&&c.sampleRate>0&&c.numerator>0&&c.denominator>0;
        bool meterChange=c.numerator!=meterN||c.denominator!=meterD;
        bool jump=running&&valid&&std::abs(c.ppq-expected)>std::max(0.0002,2*c.bpm/(60*c.sampleRate));
        if((running&&!valid)||jump||(running&&meterChange)){
            if(recording>=0&&track[recording].mode==Mode::Recording)abort();
            for(int i=0;i<lanes;++i){flush(i,true,0,out);track[i].cycle=-1;track[i].cursor=0;}
            if(recording>=0)track[recording].start=std::numeric_limits<Tick>::max();
        }
        running=valid;if(!valid)return;
        meterN=c.numerator;meterD=c.denominator;bar=std::max<Tick>(1,tpq*4*c.numerator/c.denominator);
        tick=toTick(c.ppq);barOrigin=toTick(c.barStart);
        expected=c.ppq+samples*c.bpm/(60*c.sampleRate);
    }
    template<class Out> void at(const Clock& c,int sample,Out& out){
        if(!running)return;
        tick=toTick(c.ppq+sample*c.bpm/(60*c.sampleRate));
        if(recording>=0){int i=recording;auto& l=track[i];
            if(l.mode==Mode::Armed){
                if(l.start==std::numeric_limits<Tick>::max()){auto phase=mod(tick-barOrigin,bar);l.start=tick+(phase?bar-phase:0);}
                if(tick>=l.start){
                    flush(i,true,sample,out);auto& a=l.takes[l.staging];a.count=0;a.origin=l.start;a.length=l.bars*bar;
                    l.stop=l.start+a.length;l.mode=Mode::Recording;l.captured.fill(false);l.capturedPedal=false;
                }
            }
            if(l.mode==Mode::Recording&&tick>=l.stop)complete(i,sample,out);
        }
        for(int i=0;i<lanes;++i){
            auto& l=track[i];auto& a=l.takes[l.active];
            if(l.muted||l.mode==Mode::Recording||a.length<=0)continue;
            auto phase=mod(tick-a.origin,a.length);auto cycle=(tick-a.origin-phase)/a.length;
            if(cycle!=l.cycle){
                const bool resync=l.cycle==-1;
                if(!resync)flush(i,true,sample,out);
                l.cursor=0;l.cycle=cycle;
                // On a seek/start inside the loop, skip prior events instead of replaying a burst.
                if(resync&&phase>1)while(l.cursor<a.count&&a.data[l.cursor].tick<phase)++l.cursor;
            }
            while(l.cursor<a.count&&a.data[l.cursor].tick<=phase)route(i,a.data[l.cursor++].midi,true,sample,out);
        }
    }
    template<class Out> void input(Midi m,int sample,Out& out){
        if(m.status<0x80||m.status>=0xf0||m.a>127||m.b>127)return;
        int ch=m.status&15;
        if(ch==padChannel-1&&(noteOn(m)||noteOff(m))){
            for(int i=0;i<lanes;++i)if(pad[i]==m.a){if(noteOn(m))arm(i);return;}
        }
        int i=selected;
        if(noteOn(m)){if(owner[ch][m.a]>=0)i=owner[ch][m.a];else owner[ch][m.a]=i;}
        else if(noteOff(m)){if(owner[ch][m.a]<0)return;i=owner[ch][m.a];owner[ch][m.a]=-1;}
        else if(pedal(m)){if(m.b>=64){if(pedalOwner[ch]<0)pedalOwner[ch]=i;i=pedalOwner[ch];}else if(pedalOwner[ch]>=0){i=pedalOwner[ch];pedalOwner[ch]=-1;}}
        route(i,m,false,sample,out);
        if(running&&recording==i&&track[i].mode==Mode::Recording){
            auto& l=track[i];auto status=m.status&0xf0;
            if(status!=0x80&&status!=0x90&&status!=0xb0&&status!=0xe0)return;
            if(noteOff(m)&&!l.captured[m.a])return;
            if(!append(l,std::clamp<Tick>(tick-l.start,0,l.stop-l.start-1),m)){
                l.overflow=true;abort();return;
            }
            if(noteOn(m))l.captured[m.a]=true;else if(noteOff(m))l.captured[m.a]=false;else if(pedal(m))l.capturedPedal=m.b>=64;
        }
    }
    template<class Out> void panic(int sample,Out& out){
        abort();for(int i=0;i<lanes;++i){flush(i,true,sample,out);flush(i,false,sample,out);track[i].cycle=-1;}
        for(auto& a:owner)a.fill(-1);
        pedalOwner.fill(-1);
    }
    View view(int i)const{
        auto& l=track[i];auto& a=l.takes[l.active];
        double phase=l.mode==Mode::Recording?std::clamp(double(tick-l.start)/double(l.stop-l.start),0.0,1.0):
            a.length?double(mod(tick-a.origin,a.length))/double(a.length):0;
        return {l.mode,l.bars,a.count,l.overflow,l.hasUndo,phase};
    }
    const Take& activeTake(int i)const{return track[i].takes[track[i].active];}
    int mappedPad(int i)const{return pad[i];}
    int getPadChannel()const{return padChannel;}
    bool isMuted(int i)const{return track[i].muted;}
    bool restoreTake(int i,const Take& t,int bars,int mapped,bool muted){
        if(i<0||i>=lanes||bars<1||bars>128||mapped<-1||mapped>127||t.count<0||t.count>capacity||t.length<0||t.length>tpq*4*128*32||(!t.length&&t.count))return false;
        Tick last=-1;
        for(int n=0;n<t.count;++n){
            auto e=t.data[n];auto k=e.midi.status&0xf0;
            if(e.tick<last||e.tick<0||e.tick>=t.length||e.midi.a>127||e.midi.b>127||(k!=0x80&&k!=0x90&&k!=0xb0&&k!=0xe0))return false;
            last=e.tick;
        }
        auto& l=track[i];l.takes[l.active]=t;l.bars=bars;l.muted=muted;pad[i]=mapped;l.hasUndo=false;restoreMode(l);return true;
    }
};
}
