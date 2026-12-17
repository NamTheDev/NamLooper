#include "../src/Looper.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
using namespace nam;
struct Output {int at; Midi m;};
int main(){
 auto e=std::make_unique<Engine>();std::vector<Output> events;auto out=[&](int s,Midi m){events.push_back({s,m});};
 Clock c{0,120,100,0,4,4,true};
 e->setBars(0,1);e->arm(0);
 auto block=[&](double q,int n){c.ppq=q;c.barStart=std::floor(q/4)*4;e->begin(c,n,out);for(int s=0;s<n;++s)e->at(c,s,out);};
 block(0,1);assert(e->view(0).mode==Mode::Recording);e->input({0x90,60,100},0,out);
 block(.02,49);e->input({0x80,60,0},48,out);
 block(1,150);block(4,1);assert(e->view(0).mode==Mode::Playing);assert(e->activeTake(0).count==2);
 assert((events.back().m.status&0xf0)==0x90);
 block(4.02,49);assert((events.back().m.status&0xf0)==0x80);
 e->arm(0);block(5,150);block(8,1);assert(e->view(0).mode==Mode::Recording);
 e->input({0x90,62,90},0,out);e->cancel();assert(e->activeTake(0).count==2);
 e->input({0x80,62,0},0,out);e->select(1);e->input({0x90,64,90},0,out);e->select(2);e->input({0x80,64,0},0,out);assert(events.back().m.status==0x81);
 e->mapPad(3,36);e->input({0x9f,36,90},0,out);assert(e->selection()==3&&e->view(3).mode==Mode::Armed);e->cancel();
 e->panic(0,out);e->undo(0,0,out);assert(e->view(0).mode==Mode::Empty);
 std::cout<<"PASS: one-pass capture, wrap, replacement cancellation, note routing, pad mapping, undo\n";
}
