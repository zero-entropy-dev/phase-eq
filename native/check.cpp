#include <stdio.h>
#include <stdlib.h>
#include "pretend.h"
#undef near
using namespace phase;
// The small build has no C++ library.
void* operator new(size_t n){void* p=calloc(1,n);if(!p)abort();return p;}
void operator delete(void* p) noexcept {free(p);}

static void check(bool ok,const char* what){if(!ok){printf("FAIL %s\n",what);exit(1);}}
static bool near(double a,double b,double by){return fabs(a-b)<=by;}

// The textbook bell after the bilinear transform, worked out without coefficients.
static double textbook(Band b,double hz) {
    const double pi=3.141592653589793,r=tan(pi*hz/GraphRate)/tan(pi*b.hz/GraphRate);
    const double x=b.q*(r-1/r),gain=pow(10,b.db/20);
    return 10*log10((x*x+gain)/(x*x+1/gain));
}
// Play a tone through the engine and measure it, as an ear or a meter would.
static double heard(const Band* bands,unsigned n,double hz) {
    static Engine engine;
    Profile p={n,0,{}};
    for(unsigned i=0;i<n;++i)p.bands[i]=bands[i];
    check(engine.init(GraphRate,1,p),"engine setup");
    double in=0,out=0;
    for(unsigned i=0;i<3*GraphRate;++i) {
        const float x=float(.1*sin(6.283185307179586*hz*i/GraphRate));
        float y;
        engine.process(&x,&y,1);
        if(i>=2*GraphRate){in+=double(x)*x;out+=double(y)*y;}
    }
    return 10*log10(out/in);
}

// Our presets: gentle, as loud as Flat, and no two alike. Loudness is ITU-R BS.1770's, on a
// spectrum that falls away as mastered music does.
static void ours() {
    static const Section ear[]={{1.53512485958697,-2.69169618940638,1.19839281085285,.73248077421585,-1.00103689622397},
        {1,-2,1,.99007225036621,-.00995254516602}};
    constexpr unsigned N=300;
    static double line[PresetCount][N];
    double weight[N],total=0,loud[PresetCount];
    const auto pitch=[](unsigned i){return 25*pow(720,i/(N-1.));};
    for(unsigned i=0;i<N;++i) {
        const double hz=pitch(i),o=log2(hz/120);
        const double music=hz<60?-6*log2(60/hz):o<0?0:o<3?-1.7*o:o<5?-5.1-3.2*(o-3):-11.5-6*(o-5);
        total+=weight[i]=pow(10,(music+decibels(ear[0],hz,48000)+decibels(ear[1],hz,48000))/10);
    }
    for(unsigned p=0;p<PresetCount;++p) {
        Curve c;
        check(c.load(presets[p].bands,presets[p].count),"every preset loads");
        double sum=0;
        for(unsigned i=0;i<N;++i) {
            line[p][i]=c.at(pitch(i));
            check(fabs(line[p][i])<=3.5,"a preset is gentle");
            sum+=weight[i]*pow(10,line[p][i]/10);
        }
        loud[p]=10*log10(sum/total);
        if(fabs(loud[p])>.55)printf("%ls is %+.2f dB\n",presets[p].name,loud[p]);
        check(fabs(loud[p])<=.55,"a preset is as loud as Flat");
        for(unsigned q=0;q<p;++q) {
            double apart=0;
            unsigned n=0;
            for(unsigned i=0;i<N;++i)if(pitch(i)>=50 && pitch(i)<=14000){const double d=line[p][i]-loud[p]-line[q][i]+loud[q];apart+=d*d;++n;}
            check(sqrt(apart/n)>=.85,"no two presets sound alike");
        }
    }
    puts("PASS our presets are gentle, as loud as Flat, and all different");
}
static void maths() {
    const double pitches[]={20,31.5,1000,9000,20000},levels[]={-12,-2.5,.1,12},widths[]={.25,1,10};
    // Whole numbers of waves fit the measured second, so the meter itself adds no error.
    const double tones[]={40,105,320,1000,3200,12000};
    for(double hz:pitches)for(double db:levels)for(double q:widths) {
        Curve c;
        const Band b={hz,db,q};
        check(c.load(&b,1),"valid band");
        for(unsigned i=0;i<=Curve::Steps;++i)
            check(near(c.line[i],textbook(b,20*pow(1000,double(i)/Curve::Steps)),1e-5),"graph matches the textbook bell");
        check(c.range==12,"one bell never needs a taller scale");
    }
    const Band mix[]={{60,4,.75},{104.76,-2.66,.75},{320,-12,3},{3200,9,1.4},{10500,3,.6}};
    Curve c;
    check(c.load(mix,5),"valid mix");
    for(double hz:tones)
        check(near(c.at(hz),heard(mix,5,hz),.001),"graph matches the engine's sound");
    puts("PASS the graph matches the formula, and a tone measured through the engine");
}

static Curve one(double db=0) {
    Curve c;
    const Band b={1000,db,1};
    check(c.load(&b,1),"one band");
    c.area={50,20,600,240};
    return c;
}
static void gestures() {
    Curve c=one();
    const Point h=c.handle(0);
    check(near(h.x,c.x(1000),1e-9) && near(h.y,140,1e-9) && near(c.hz(h.x),1000,1e-6),"a flat dot sits on the middle line");
    check(c.hit({h.x+13,h.y})==0 && c.hit({h.x+15,h.y})<0,"the dot is easy to grab, not too easy");

    check(c.press(h,false,false),"grab");
    check(!c.drag({h.x+7,h.y-2},false) && c.bands[0].db==0 && c.bands[0].hz==1000,"a shaky click changes nothing");
    check(c.drag({h.x+90,h.y-60},false) && near(c.bands[0].db,6,1e-9),"up is louder");
    check(near(c.handle(0).x,h.x+90,1e-6) && near(c.handle(0).y,h.y-60,1e-9),"sideways is pitch, and the dot stays under the pointer");
    c.drag({h.x+4,h.y-60},false);
    check(c.bands[0].hz==1000 && near(c.bands[0].db,6,1e-9),"back near where it began it finds its pitch again");
    c.drag({h.x,h.y-5000},false);
    check(c.bands[0].db==12,"loudness stops at the top");
    c.drag({h.x,h.y+5000},false);
    check(c.bands[0].db==-12,"loudness stops at the bottom");
    c.drag({h.x,h.y},false);
    check(near(c.bands[0].db,0,1e-12),"returning to the start undoes the drag");
    c.release();
    check(!c.dragging && !c.drag({h.x,h.y-60},false),"nothing moves after release");

    // Shift slows the drag from where it is, without a jump.
    c=one();c.press(h,false,false);
    c.drag({h.x,h.y-60},false);
    c.drag({h.x,h.y-60},true);
    check(near(c.bands[0].db,6,1e-9),"pressing Shift must not jump");
    c.drag({h.x,h.y-80},true);
    check(near(c.bands[0].db,6.3,1e-9),"Shift moves at 15% speed");
    c.release();
    c=one();c.press(h,false,false);
    c.drag({h.x+100,h.y-60},false);c.drag({h.x+100,h.y-60},true);
    check(near(c.handle(0).x,h.x+100,1e-6) && near(c.bands[0].db,6,1e-9),"nor may it jump sideways");
    c.drag({h.x+120,h.y-60},true);check(near(c.handle(0).x,h.x+103,1e-6),"and sideways is as fine");
    c.drag({h.x+120,h.y-60},false);c.drag({h.x+130,h.y-60},false);
    check(near(c.handle(0).x,h.x+113,1e-6),"letting go of it carries on from there");
    c.release();

    // The pitch holds still until the pointer has clearly gone sideways, then nothing jumps.
    c=one(3);
    const Point three=c.handle(0);
    check(c.press(three,false,false),"grab for pitch");
    c.drag({three.x+200,three.y-2},false);
    check(near(c.bands[0].hz,10000,1e-6) && c.bands[0].db==3,"straight sideways leaves the loudness alone");
    c.cancel();check(c.bands[0].hz==1000 && c.bands[0].db==3,"cancelling puts back both");
    c.press(three,false,false);
    for(int i=0;i<=80;++i)c.drag({three.x+i*.1,three.y-i},false);
    check(c.bands[0].hz==1000 && c.bands[0].db>9,"a drag that leans a little keeps its pitch");
    c.cancel();
    c.press(three,false,false);
    double seen=three.x;
    for(double by=0;by<=60;by+=.5) {
        c.drag({three.x+by,three.y-40},false);
        const double now=c.handle(0).x;
        check(now>=seen-1e-9 && now-seen<.7 && now<=three.x+by+1e-9,"the dot catches up without a jump");
        seen=now;
    }
    check(near(seen,three.x+60,1e-6),"and is then under the pointer");
    c.drag({h.x+1e9,0},false);check(c.bands[0].hz==20000,"pitch stops at 20 kHz");
    c.drag({h.x-1e9,0},false);check(c.bands[0].hz==20,"pitch stops at 20 Hz");
    c.release();

    // Dragged past another, the held dot stays the held one and the one on top.
    const Band pair[]={{300,3,1},{3000,3,1}};
    check(c.load(pair,2),"a pair to cross");
    c.selected=1;
    c.press(c.handle(0),false,false);
    c.drag({c.x(3000),c.y(3)},false);
    check(c.selected==0 && near(c.bands[0].hz,3000,1) && c.bands[1].hz==3000 && c.hit(c.handle(0))==0,"level with another, the held dot is on top");
    c.drag({c.x(9000),c.y(3)},false);c.release();
    check(c.selected==0 && c.bands[0].hz>8900 && c.beside(-1)==1 && c.beside(1)<0 && c.place(0)==2 && c.place(1)==1,"dots can cross, and are counted as they stand");

    c=one(5);
    check(!c.press(c.handle(0),true,false) && c.bands[0].db==0 && !c.dragging,"a double-click resets the loudness");
    check(!c.press({60,30},false,false) && c.selected==0,"a press on empty graph does not drag");
    check(c.wheel({60,30},1) && near(c.bands[0].q,1.15,1e-12),"the wheel sharpens");
    for(int i=0;i<100;++i)c.wheel({60,30},1);
    check(c.bands[0].q==10,"sharpness has a limit");
    c.wheel({60,30},-1,true);check(near(c.bands[0].q,10/pow(1.15,.2),1e-12),"Shift scrolls in finer steps");
    // The width drawn on the graph is where the sound itself has really fallen to half.
    static const double widths[]={.25,1,10};
    for(double q:widths) {
        Curve d=one(6);
        check(d.replace({1000,6,q,Bell}) || d.bands[0].q==q,"set the width");
        const double by=d.reaches(0);
        check(near(d.alone(0,1000*by),3,.1) && near(d.alone(0,1000/by),3,.1),"the drawn width is the real one");
    }
    check(c.nudge(0,1,false) && c.bands[0].db==.5 && c.nudge(0,-1,true) && near(c.bands[0].db,.4,1e-12),"arrow keys change loudness");
    check(c.nudge(1,0,false) && near(c.bands[0].hz,1000*pow(2,.5/6),1e-9),"arrow keys change pitch");
    check(c.press(c.handle(0),false,false) && !c.nudge(0,1,false) && !c.wheel({60,30},1),"keys and wheel wait for a drag");

    const Band two[]={{1000,12,1},{1100,0,1}},bad={1000,13,1};
    check(c.load(two,2) && c.range==12 && c.selected==1,"two bands");
    c.area={50,20,600,240};
    const double top=c.handle(1).y;
    check(c.press(c.handle(1),false,false),"grab the second dot");
    c.drag({c.x(1100),top-60},false);
    check(c.range==12,"the scale holds still during a drag");
    c.release();
    check(c.range>12,"the scale grows once the dot is let go");
    check(!c.load(&bad,1) && c.count==2,"an invalid band is refused and changes nothing");
    puts("PASS drag, fine drag, pitch, reset, wheel, keys and limits");
}
static void adding() {
    Curve c=one();
    const double line=c.y(0);
    check(c.onLine({200,line+6}) && !c.onLine({200,line+12}) && !c.onLine({c.handle(0).x+5,line}),"the line can be grabbed, away from dots");
    check(c.press({200,line},false,false) && c.pulling && c.count==1,"a press on the line waits");
    check(!c.drag({200,line-4},false) && c.count==1,"a small wobble adds nothing");
    c.release();
    check(c.count==1 && !c.pulling,"a click on the line adds nothing");
    c.press({200,line},false,false);
    check(c.drag({205,line-60},false) && c.count==2 && c.selected==0 && near(c.bands[0].db,6,1e-9) && near(c.x(c.bands[0].hz),200,.1),
        "pulling adds a dot where the line was held and shapes it at once");
    c.drag({260,line-30},false);
    check(near(c.bands[0].db,3,1e-9) && near(c.x(c.bands[0].hz),260,.1),"the same pull keeps shaping, both ways");
    c.cancel();
    check(c.count==1 && c.bands[0].hz==1000 && !c.dragging,"Escape takes the new dot away again");
    check(!c.press({200,line},true,false) && c.count==1,"a double-click on the line adds nothing");

    check(c.press(c.handle(0),false,false) && c.drag({0,0},false) && c.bands[0].db==12 && c.bands[0].hz<30,"a drag to undo");
    c.cancel();
    check(c.bands[0].db==0 && c.bands[0].hz==1000,"Escape puts a dragged dot back");
    check(c.add() && c.bands[0].hz==141.4 && c.selected==0 && c.bands[0].db==0,"a new dot goes in the widest gap, flat");
    check(c.remove(0) && c.count==1 && c.bands[0].hz==1000 && c.selected==0,"remove");
    check(c.remove(0) && !c.count && c.selected==-1 && !c.remove(0),"remove the last one");
    c.area={50,20,600,240};
    check(c.press({200,c.y(0)},false,false) && c.drag({200,c.y(0)-40},false) && c.count==1,"the line works with no dots at all");
    c.release();
    while(c.add()){}
    check(c.count==MaxBands && !c.onLine({100,c.y(c.at(c.hz(100)))}),"sixteen dots is the limit");
    check(c.removeFlat()==15 && c.count==1 && c.bands[0].db!=0 && c.selected==0,"flat dots clear without touching the sound");
    puts("PASS pull the line, Escape, add, remove and the limit");
}

static void volumes() {
    const auto with=[](double db,unsigned n=1){Settings s;s.count=n;for(unsigned i=0;i<n;++i)s.bands[i]={1000,db,1};return s;};
    check(gain(with(12))==0 && gain(with(3,3))==0,"a boost leaves the overall volume alone");
    check(room(with(3))==0 && room(with(6))==-3 && room(with(-9))==0 && room(with(3,3))<=-6 && room(with(3,3))>=-6.1,
        "copied text makes room, because other programs have no limiter");
    BYTE data[BytesMax];
    Settings back,s=with(6);
    check(decode(data,encode(s,data),back) && back.is(s),"a boost survives Windows");
    s.manual=true;s.preamp=-4;
    check(decode(data,encode(s,data),back) && back.is(s),"a chosen volume survives Windows");
    static const double past[]={-6.3,-3};
    for(double old:past) {
        s.preamp=old;
        check(decode(data,encode(s,data),back) && !back.manual && gain(back)==0,"a volume an older version chose by itself is dropped");
    }
    data[0]='X';check(!decode(data,40,back),"unknown data is refused");
    Curve c;
    check(c.volume(-3) && c.manual && !c.volume(-3) && !c.volume(13) && c.volume(-.04) && !c.manual && !signbit(c.preamp),"0 means no volume was chosen");
    // The volume carries every dot and the line with it.
    const Band three[]={{100,6,1},{1000,-3,1},{8000,4,1}};
    check(c.load(three,3),"three dots");
    c.area={50,20,600,240};
    double was[3];
    for(unsigned i=0;i<3;++i)was[i]=c.handle(i).y;
    const double zero=c.y(0);
    c.hold(zero+3,false);
    check(c.slide(zero+63,false) && near(c.lift,-6,1e-9) && c.preamp==-6,"the volume follows the pointer, on the graph's own scale");
    for(unsigned i=0;i<3;++i)check(near(c.handle(i).y,was[i]+60,1e-9) && same(c.bands[i],three[i]),"every dot moves as far, and keeps its own setting");
    check(near(c.total(1000)-c.at(1000),-6,1e-9) && c.onLine({c.x(300),c.y(c.total(300))}),"so does the line");
    // A tenth of a dB is a pixel or more. The graph must not move in steps.
    for(int i=1;i<=8;++i){c.slide(zero+63+i/8.,false);check(near(c.handle(0).y,was[0]+60+i/8.,1e-9),"it moves smoothly, between the steps that are saved");}
    c.slide(zero+63,true);c.slide(zero+83,true);check(near(c.lift,-6.4,.11),"Shift moves at 15% speed");
    c.slide(zero+5,false);c.release();
    c.hold(c.y(c.lift),false);c.slide(zero+2,false);check(c.lift==0 && !c.manual,"it catches on 0");
    c.slide(-9000,false);check(c.lift==12 && c.preamp==12 && near(c.y(c.lift),c.area.y,1e-9),"it reaches the top of the graph and stops");
    c.slide(9000,false);check(c.lift==-24 && c.range==12,"and at the bottom, with the scale held still");
    c.cancel();check(!c.sliding && c.lift==c.preamp && c.lift!=-24,"Escape puts the graph back");
    c.volume(-24);check(c.lift==-24 && c.range>=24 && c.handle(1).y<=c.area.y+c.area.h,"at rest the scale makes room for it");
    c.volume(0);check(c.lift==0 && c.range==12 && near(c.handle(0).y,was[0],1e-9),"and 0 puts everything back");
    const Settings quiet=[&]{c.volume(-5);const Settings s_=c.settings();c.volume(0);return s_;}();
    check(c.load(quiet) && c.lift==-5,"a saved sound opens where its volume puts it");
    puts("PASS overall volume and the engine's format");
}

static void shelving() {
    const Band mix[]={{105,6,.7,Low},{1000,-3,1,Bell},{8000,-9,.5,High}};
    const double tones[]={20,40,105,320,1000,3200,8000,12000};
    Curve c;
    check(c.load(mix,3),"valid shelves");
    for(double hz:tones)check(near(c.at(hz),heard(mix,3,hz),.001),"the graph shows what a shelf sounds like");
    check(near(c.alone(0,20),6,.15) && near(c.alone(0,105),3,1e-6) && near(c.alone(0,5000),0,.01),"a bass shelf lifts everything below");
    check(near(c.alone(2,20000),-9,.35) && near(c.alone(2,8000),-4.5,1e-6) && near(c.alone(2,100),0,.01),"a treble shelf lowers everything above");

    c=one(6);
    check(!c.reshape(Bell) && c.reshape(Low) && c.bands[0].kind==Low && c.bands[0].q==.7 && c.bands[0].db==6 && !c.reshape(3),"a dot can become a shelf");
    const Point h=c.handle(0);
    check(h.x==c.area.x && near(h.y,c.y(c.at(20)),1e-6),"its dot sits at the bass end of the line");
    c.press(h,false,false);c.drag({h.x,h.y+30},false);
    check(near(c.handle(0).y,h.y+30,1.5) && c.bands[0].hz==1000,"and follows the pointer");
    const double loud=c.bands[0].db;
    c.drag({h.x+60,h.y+30},false);
    check(near(c.bands[0].hz,1995.26,.01) && c.bands[0].db==loud && c.handle(0).x==h.x,"sideways moves where it starts, and the dot stays at its end");
    c.release();
    // One that starts at the very edge is only half-way up there, and still keeps up.
    Curve edge=one(2);
    edge.reshape(Low);edge.replace({20,2,.7,Low});
    const Point e=edge.handle(0);
    edge.press(e,false,false);edge.drag({e.x,e.y-20},false);
    check(near(edge.handle(0).y,e.y-20,1.5),"even one that starts at the edge");
    check(!c.press(c.handle(0),true,false) && c.bands[0].kind==Low && c.bands[0].db==0,"a double-click keeps the shelf and flattens it");
    check(c.add(8000,High) && c.selected==1 && c.bands[1].kind==High && c.bands[1].db==0 && c.bands[1].q==.7,"add a treble shelf, flat");

    // The ends of the line are the bass and treble, until they have a dot.
    Curve line=one();
    const Point left={line.area.x+3,line.y(0)},last={line.area.x+line.area.w-2,line.y(0)};
    check(line.end(left)==Low && line.end(last)==High && line.end({line.area.x+40,left.y})==Bell && line.onLine(left) && line.onLine({line.area.x-6,left.y}),"both ends can be pulled");
    check(line.press(left,false,false) && line.drag({left.x,left.y-40},false) && line.count==2 && line.bands[line.selected].kind==Low &&
        line.bands[line.selected].hz==105 && near(line.handle(unsigned(line.selected)).y,left.y-40,1.5),"pulling the left end lifts all the bass");
    line.drag({left.x+60,left.y-40},false);
    check(near(line.bands[line.selected].hz,105*pow(1000,.1),.01),"and the same pull sideways moves where it stops");
    line.release();
    check(line.end(left)==Bell && line.beside(1)>=0 && line.bands[line.beside(1)].kind==Bell && line.beside(-1)<0,"its dot is the first one");
    check(line.press(last,false,false) && line.drag({last.x,last.y+40},false) && line.bands[line.selected].kind==High && line.beside(1)<0,"and the right end is the treble");
    line.release();
    line.add(60,Low);
    check(line.handle(0).x!=line.handle(1).x,"two on one end sit side by side");

    Settings s,back;
    s.count=3;memcpy(s.bands,mix,sizeof mix);
    BYTE data[BytesMax];
    const unsigned n=encode(s,data);
    check(n==91 && !memcmp(data,"PEQ2",4) && decode(data,n,back) && back.is(s) && !back.manual,"shelves survive Windows");
    data[3]='1';check(!decode(data,n,back),"the older format never carries one");
    s.bands[0].kind=s.bands[2].kind=Bell;
    check(encode(s,data)==88 && !memcmp(data,"PEQ1",4),"a sound without shelves looks the same as ever");
    puts("PASS bass and treble shelves: graph, sound, dragging and format");
}

static void pasting() {
    // As AutoEq publishes them.
    const Pasted p=readText(L"Preamp: -6.4 dB\nFilter 1: ON LSC Fc 105 Hz Gain 6.2 dB Q 0.70\nFilter 2: ON PK Fc 2,500 Hz Gain -2.7 dB Q 1.41\r\n"
        L"Filter 3: ON HSC Fc 10000 Hz Gain -1.5 dB Q 0.70\nFilter 4: OFF PK Fc 50 Hz Gain 9 dB Q 1\n\n# a note: nothing\n");
    check(p.ok && p.sound.count==3 && p.sound.bands[0].kind==Low && p.sound.bands[0].hz==105 && p.sound.bands[0].db==6.2 && p.sound.bands[0].q==.7 &&
        p.sound.bands[1].hz==2500 && p.sound.bands[1].kind==Bell && p.sound.bands[2].kind==High,"read a headphone correction");
    check(!p.sound.manual && wcsstr(p.why,L"3 dots"),"a volume that only made room is left out, because the limiter does that");
    check(readText(L"Preamp: -15 dB\nFilter: ON PK Fc 100 Hz Gain 3 dB Q 1").sound.preamp==-15,"a volume someone chose is kept");
    check(readText(L"preamp: 2 dB\nfilter: on pk fc 100 hz gain \u22123,5 db q 1").sound.bands[0].db==-3.5,"any capitals, minus sign or comma");
    static const wchar_t* const no[]={L"",L"hello",L"https://example.com/a: b",L"GraphicEQ: 20 0; 100 3",L"Filter 1: ON LP Fc 100 Hz",L"Filter 1: ON PK Fc 100 Hz Gain 3 dB",
        L"Filter 1: ON PK Fc 100 Hz Gain 3 dB BW Oct 1",L"Filter 1: ON LS Fc 100 Hz Gain 3 dB",L"Channel: L\nFilter 1: ON PK Fc 100 Hz Gain 3 dB Q 1",
        L"Filter 1: ON PK Fc abc Hz Gain 3 dB Q 1",L"Filter 1: ON PK",L"Preamp:"};
    for(const wchar_t* t:no){const Pasted q=readText(t);check(!q.ok && q.why[0],"text Phase can't follow exactly is refused, and says so");}
    const Pasted far_=readText(L"Filter 1: ON PK Fc 5 Hz Gain 20 dB Q 1\nFilter 2: ON PK Fc 100 Hz Gain 2 dB Q 1");
    check(far_.ok && far_.sound.bands[0].hz==20 && far_.sound.bands[0].db==12 && wcsstr(far_.why,L"1 dot was out of range"),"a value out of range is moved, and says so");
    wchar_t many[2048]=L"";
    for(int i=0;i<17;++i)wcscat(many,L"Filter: ON PK Fc 100 Hz Gain 1 dB Q 1\n");
    check(!readText(many).ok,"too many dots are refused, not dropped");

    // What Phase copies, Phase reads back.
    Settings s;
    wchar_t text[2048];
    s.count=MaxBands;
    for(unsigned i=0;i<s.count;++i)s.bands[i]={100.+i,i%2?11.25:-12.,1.5,i%3};
    check(writeText(s,text)<2047 && readText(text).ok && readText(text).sound.is(s),"copy and paste gives the same sound");
    s.count=2;s.manual=true;s.preamp=-20;
    writeText(s,text);check(readText(text).sound.is(s),"with its volume");
    puts("PASS pasting headphone corrections, and copying back out");
}

static wchar_t folder[MAX_PATH];
static void clear() {
    wchar_t path[MAX_PATH];
    static const wchar_t* const names[]={L"eq-curves",L"eq-curves-shelves",L"eq-favorite",L"Outputs\\Preview\\eq-session",
        L"Outputs\\0000000A-0000-0000-0000-000000000000\\eq-session",L"Outputs\\0000000B-0000-0000-0000-000000000000\\eq-session",
        L"Outputs\\0000000C-0000-0000-0000-000000000000\\eq-session"};
    for(const wchar_t* n:names){swprintf(path,MAX_PATH,L"%ls\\%ls",folder,n);DeleteFileW(path);}
}
static Editor& fresh(Pretend& pc) {
    static Editor* e;
    delete e;
    e=new Editor;
    check(e->begin(pc,folder),"open the test folder");
    e->curve.area={50,20,600,240};
    return *e;
}
static bool holds(Pretend& pc,int device,const Settings& s) {
    BYTE data[BytesMax];
    const unsigned n=encode(s,data);
    return pc.devices[device].size==n && !memcmp(pc.devices[device].sound,data,n);
}
static void settle(Editor& e,Pretend& pc,int looks=3){while(looks--){pc.clock+=1100;e.tick(true);}}

static void saving() {
    clear();
    Library l;
    Shelf shelf;
    Draft d,back;
    check(l.open(folder) && l.read(shelf)==Kept::Ok && !shelf.count && l.restore(nullptr,back)==Kept::Missing,"nothing saved yet");
    Settings s;
    s.count=2;s.bands[0]={31.5,.1,.7};s.bands[1]={10500.123456789,-11.999999999999998,10};
    const wchar_t* odd=L"Caf\u00e9 \"late\" \\ \u97f3\u697d \U0001F3A7";
    check(l.save(odd,s,nullptr)==Library::Saved::Ok && l.read(shelf)==Kept::Ok && shelf.count==1 && !wcscmp(shelf.list[0].name,odd) &&
        shelf.list[0].sound.is(s),"any name and every digit come back");
    Settings t=s;t.manual=true;t.preamp=-2.5;
    check(l.save(odd,t,nullptr)==Library::Saved::Changed && l.save(L"caf\u00e9 \"LATE\" \\ \u97f3\u697d \U0001F3A7",t,&s)==Library::Saved::Ok &&
        l.read(shelf)==Kept::Ok && shelf.count==1 && shelf.list[0].sound.is(t),"replacing needs the version you saw");
    check(l.save(odd,s,&s)==Library::Saved::Changed && l.save(L"  ",s,nullptr)==Library::Saved::Failed,"a stale or nameless save is refused");
    d.now.current=s;d.now.kept=true;d.now.saved=t;copy(d.now.name,odd);d.now.selected=1;
    d.hasOther=true;d.other.current=t;d.other.selected=0;d.isB=d.bypassed=true;
    check(l.remember(nullptr,d) && l.restore(nullptr,back)==Kept::Ok && back.now.current.is(s) && back.now.kept && back.now.saved.is(t) &&
        !wcscmp(back.now.name,odd) && back.hasOther && back.other.current.is(t) && !back.other.kept && back.isB && back.bypassed && back.now.selected==1,
        "the whole session comes back");
    wchar_t path[MAX_PATH];
    swprintf(path,MAX_PATH,L"%ls\\eq-curves",folder);
    HANDLE f=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);
    DWORD n;
    WriteFile(f,"damaged",7,&n,nullptr);CloseHandle(f);
    check(l.read(shelf)==Kept::Bad && l.save(L"New",s,nullptr)==Library::Saved::Failed && GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES,
        "a damaged file is never overwritten");
    static const char* const bad[]={"","[","[{\"Hz\":1}]","[{\"Hz\":100,\"Db\":0,\"Q\":1}","[{\"Hz\":1e999,\"Db\":0,\"Q\":1}]",
        "{\"Bands\":[]}","{\"Preamp\":1}","{\"Bands\":[],\"Preamp\":99}","[[[[","{\"a\\ud8\":[]}"};
    for(const char* b:bad){Reader r(b,strlen(b));check(!r.sound(t),"malformed text is refused");}
    clear();

    // A shelf never reaches the file that the other editor reads and rewrites.
    const auto sees=[&](const wchar_t* file,const wchar_t* name){
        wchar_t from[MAX_PATH],other[MAX_PATH];
        Library alone;
        swprintf(other,MAX_PATH,L"%ls\\alone",folder);check(alone.open(other),"a second folder");
        swprintf(from,MAX_PATH,L"%ls\\%ls",folder,file);swprintf(path,MAX_PATH,L"%ls\\eq-curves",other);
        Shelf one_;
        const bool there=CopyFileW(from,path,FALSE) && alone.read(one_)==Kept::Ok && one_.find(name);
        DeleteFileW(path);
        return there;
    };
    Settings bell=s,shelf_=s;
    shelf_.bands[0].kind=Low;
    check(l.save(L"Plain",bell,nullptr)==Library::Saved::Ok && l.save(L"Deep",shelf_,nullptr)==Library::Saved::Ok && l.read(shelf)==Kept::Ok &&
        shelf.count==2 && shelf.find(L"deep")->sound.is(shelf_) && shelf.find(L"Plain")->sound.is(bell),"both kinds come back together");
    check(sees(L"eq-curves",L"Plain") && !sees(L"eq-curves",L"Deep") && sees(L"eq-curves-shelves",L"Deep") && !sees(L"eq-curves-shelves",L"Plain"),"from separate files");
    check(l.save(L"Plain",shelf_,&bell)==Library::Saved::Ok && l.save(L"Deep",bell,&shelf_)==Library::Saved::Ok && l.read(shelf)==Kept::Ok && shelf.count==2 &&
        sees(L"eq-curves",L"Deep") && !sees(L"eq-curves",L"Plain"),"a sound moves when it gains or loses a shelf");
    Settings loud=bell;loud.manual=true;loud.preamp=6;
    check(l.save(L"Loud",loud,nullptr)==Library::Saved::Ok && sees(L"eq-curves",L"Loud"),"+6 dB is still shared");
    Settings louder=loud;louder.preamp=12;
    check(l.save(L"Loud",louder,&loud)==Library::Saved::Ok && !sees(L"eq-curves",L"Loud") && sees(L"eq-curves-shelves",L"Loud") && l.read(shelf)==Kept::Ok &&
        shelf.find(L"Loud")->sound.is(louder) && l.forget(L"Loud")==Library::Saved::Ok,"a volume the other editor would refuse is kept from it");
    check(l.rename(L"plain",L"Deep")==Library::Saved::Taken && l.rename(L"Plain",L" ")==Library::Saved::Failed && l.rename(L"Gone",L"New")==Library::Saved::Changed,"a rename can't lose another sound");
    check(l.rename(L"plain",L"PLAIN")==Library::Saved::Ok && l.rename(L"Deep",odd)==Library::Saved::Ok && l.read(shelf)==Kept::Ok && shelf.count==2 &&
        !wcscmp(shelf.find(L"plain")->name,L"PLAIN") && shelf.find(odd)->sound.is(bell),"rename");
    // The player can't see "PLAIN", so it may save one of its own.
    swprintf(path,MAX_PATH,L"%ls\\alone",folder);
    wchar_t theirs[MAX_PATH],ours[MAX_PATH];
    Library player;
    check(player.open(path) && player.save(L"Plain",bell,nullptr)==Library::Saved::Ok,"the player's own file");
    swprintf(theirs,MAX_PATH,L"%ls\\eq-curves",path);swprintf(ours,MAX_PATH,L"%ls\\eq-curves",folder);
    check(CopyFileW(theirs,ours,FALSE) && l.read(shelf)==Kept::Ok && shelf.count==2 && shelf.find(L"PLAIN")->sound.is(shelf_) && shelf.find(L"Plain (2)")->sound.is(bell),"both are kept");
    check(l.forget(L"PLAIN")==Library::Saved::Ok && l.read(shelf)==Kept::Ok && shelf.count==1 && shelf.find(L"Plain (2)"),"and deleting one leaves the other");
    DeleteFileW(theirs);swprintf(theirs,MAX_PATH,L"%ls\\eq-curves.lock",path);DeleteFileW(theirs);RemoveDirectoryW(path);
    clear();
    puts("PASS saved sounds, names, renaming, shelves apart, sessions and damaged files");
}

static void editing() {
    clear();
    Pretend pc;
    Editor& e=fresh(pc);
    wchar_t text[TextMax];
    check(e.linked && !wcscmp(e.device,L"Headphones (WH-1000XM3)") && !wcscmp(e.title(),L"Flat") && e.clean() && !e.canToggle() && !pc.writes,
        "a new device opens flat and nothing is written");
    const auto drag=[&](unsigned i,double by){
        const Point h=e.curve.handle(i);
        check(e.curve.press(h,false,false),"grab");
        for(int k=1;k<=10;++k){e.curve.drag({h.x,h.y-by*k/10},false);e.edited();if(k%3==0)e.apply();}
        e.curve.release();e.dragEnded();e.apply();
    };
    drag(5,60);
    check(e.enabled && holds(pc,0,e.curve.settings()) && !wcscmp(e.title(),L"Custom") && !e.clean() && e.volume()==0,"a drag reaches the device and leaves the volume alone");
    check(e.undo(false) && e.curve.settings().flat() && !e.canUndo(false),"one drag is one undo");
    e.apply();check(!e.enabled && e.undo(true) && e.curve.bands[5].db==6,"redo");e.apply();
    const Settings six=e.curve.settings();
    for(int i=0;i<8;++i){e.curve.wheel({0,0},1);e.edited(true);pc.clock+=50;}
    check(e.undo(false) && e.curve.settings().is(six),"a spin of the wheel is one undo");e.apply();
    e.curve.press(e.curve.handle(5),false,false);e.curve.drag({0,0},false);e.edited();e.curve.cancel();e.dragCancelled();e.apply();
    check(e.curve.settings().is(six) && holds(pc,0,six) && e.undo(false) && e.curve.settings().flat(),"Escape leaves no undo step behind");
    e.undo(true);e.apply();

    settle(e,pc);e.status(text);
    check(e.health==Health::Running && wcsstr(text,L"Version A is working"),"the engine's own report counts as working");
    pc.devices[0].lag=7;settle(e,pc);e.status(text);check(wcsstr(text,L"older one") && e.worried(),"an undelivered sound is admitted");pc.devices[0].lag=0;
    pc.devices[0].state=2;settle(e,pc);e.status(text);check(wcsstr(text,L"enhancements are off"),"the Windows switch is noticed");
    pc.devices[0].state=0;settle(e,pc);e.status(text);check(wcsstr(text,L"without Phase"),"sound without the engine is noticed");
    pc.music=false;settle(e,pc);check(e.health==Health::Idle,"silence is not an alarm");pc.music=true;pc.devices[0].state=1;
    pc.accepting=false;settle(e,pc);e.status(text);check(e.blocked() && e.worried() && wcsstr(text,L"Click Fix"),"a missing Windows setting is noticed");
    pc.accepting=true;settle(e,pc);check(!e.blocked() && e.health==Health::Running,"and forgotten once it is back");

    e.removeDot(5);e.status(text);
    check(e.curve.count==9 && e.canUndoNotice && !wcscmp(text,L"Removed the 1,000 Hz dot.") && e.undo(false) && e.curve.settings().is(six),"remove says so and undoes");
    e.removeFlat();e.apply();
    check(e.curve.count==1 && e.curve.bands[0].db==6 && e.volume()==0 && e.undo(false),"clearing flat dots keeps the sound");e.apply();

    e.toggle();e.status(text);
    check(!e.enabled && e.bypassed && wcsstr(text,L"EQ is off") && e.canToggle(),"EQ off");
    drag(5,-30);check(!e.enabled,"edits while off stay silent");
    e.toggle();check(e.enabled && !e.bypassed && holds(pc,0,e.curve.settings()),"EQ back on with the latest edit");
    puts("PASS drags, undo, wheel, Escape, EQ on and off, and honest status");
}

static void comparing() {
    clear();
    Pretend pc;
    Editor& e=fresh(pc);
    e.choosePreset(Warm);
    check(!wcscmp(e.title(),L"Warm") && e.clean() && e.enabled && e.saveAs(L"Night",false) && e.kept && !e.saveAs(L"night",false),"save under a name once");
    const Settings warm=e.curve.settings();
    e.compare(true);
    check(e.isB && !e.kept && e.curve.settings().is(warm),"B starts as a copy without the name");
    e.choosePreset(Electronic);
    const Settings electronic=e.curve.settings();
    for(int i=0;i<12;++i){e.compare(i%2);check(holds(pc,0,i%2?electronic:warm),"each side sounds like itself");}
    check(e.isB && e.undo(false) && e.curve.settings().is(warm),"undo in B is B's own");e.undo(true);e.apply();
    e.compare(false);check(!e.canUndo(true) && !wcscmp(e.title(),L"Night") && e.clean(),"A keeps its name and history");
    e.curve.volume(-5);e.edited();e.apply();
    check(!e.clean() && e.save() && e.clean(),"save over the loaded sound");
    e.compare(true);
    check(!e.save(),"B has no name to save over");
    e.toggle();e.compare(false);e.compare(true);check(!e.enabled,"comparing respects EQ off");
    e.saveDraft();
    Editor& again=fresh(pc);
    check(again.isB && again.bypassed && again.curve.settings().is(electronic) && again.hasOther,"reopening remembers B and EQ off");
    again.compare(false);again.toggle();
    check(!wcscmp(again.title(),L"Night") && again.curve.manual && again.curve.preamp==-5 && again.clean(),"and A with its name and volume");
    Shelf shelf;
    check(again.library.read(shelf)==Kept::Ok,"read");
    again.choosePreset(0);again.chooseSaved(shelf.list[0]);
    check(again.enabled && again.curve.preamp==-5,"load a saved sound");
    again.forget(L"NIGHT");
    check(!again.kept && again.library.read(shelf)==Kept::Ok && !shelf.count,"delete a saved sound");
    // A slide of the volume is one undo. A rename reaches both sides. A paste has no name.
    e.curve.volume(0);e.edited();e.apply();
    e.curve.hold(e.curve.y(0),false);
    for(int i=1;i<=5;++i){pc.clock+=2000;e.curve.slide(e.curve.y(-i),true);e.curve.slide(e.curve.y(-i),false);e.curve.volume(-i);e.edited();}
    e.curve.release();e.dragEnded();e.apply();
    check(e.volume()==-5 && e.undo(false) && e.volume()==0,"one slide is one undo");
    const Settings steady=e.curve.settings();
    const int dotBefore=e.curve.selected;
    e.curve.hold(e.curve.y(0),false);e.curve.volume(-9);e.edited();e.curve.cancel();e.dragCancelled();
    check(!e.curve.sliding && e.curve.settings().is(steady) && e.curve.lift==0 && e.curve.selected==dotBefore,"Escape cancels a slide");
    e.saveAs(L"Before",false);
    check(e.rename(L"before",L"After") && e.kept && !wcscmp(e.name,L"After") && e.clean(),"rename the sound that is open");
    e.saveAs(L"Second",false);
    check(!e.rename(L"Second",L"after") && !wcscmp(e.name,L"Second"),"not over another one");
    const Settings was=e.curve.settings();
    e.paste(readText(L"GraphicEQ: 1 2"));check(e.curve.settings().is(was) && e.kept && e.notice[0],"a paste that fails changes nothing");
    e.paste(readText(L"Filter 1: ON LSC Fc 105 Hz Gain 4 dB Q 0.7"));
    check(!e.kept && e.curve.count==1 && holds(pc,0,e.curve.settings()) && e.undo(false) && e.curve.settings().is(was),"a paste plays at once and undoes");
    e.apply();
    // An update must not change a sound in use, nor call it something it isn't.
    e.choosePreset(0);e.curve.load(oldPresets[0].bands,oldPresets[0].count);e.edited();e.apply();e.saveDraft();
    Editor& later=fresh(pc);
    check(!wcscmp(later.title(),L"Warm (old)") && later.clean() && later.canFlatten() && later.curve.count==3 && later.curve.bands[0].db==3.5,
        "a preset from before 0.8 keeps its sound and says it's old");
    puts("PASS presets, saving, renaming, pasting, A and B, and reopening");
}

static void devices() {
    clear();
    Pretend pc;
    Editor& e=fresh(pc);
    wchar_t text[TextMax];
    e.choosePreset(Warm);
    const Settings warm=e.curve.settings();
    e.curve.nudge(0,1,false);e.edited();
    const Settings late=e.curve.settings();
    check(e.show(pc.devices[1].id) && holds(pc,0,late) && !e.curve.settings().shaped() && !e.canUndo(false),"leaving a device saves its last edit and takes no undo along");
    pc.play(pc.devices[1].id);e.picked(pc.devices[1].id,true);
    e.choosePreset(Electronic);
    const Settings electronic=e.curve.settings();
    pc.now=0;e.tick(false);check(!wcscmp(e.id,pc.devices[1].id),"the window waits while you are busy");
    e.status(text);check(wcsstr(text,L"but Windows is playing through Headphones"),"and says where the sound is");
    e.tick(true);check(!wcscmp(e.id,pc.devices[0].id) && e.curve.settings().is(late),"then follows the sound");
    e.show(pc.devices[1].id);e.picked(pc.devices[1].id,false);
    check(e.curve.settings().is(electronic),"each device keeps its own sound");
    settle(e,pc);check(!wcscmp(e.id,pc.devices[1].id),"a device you picked stays until Windows catches up");
    pc.now=1;settle(e,pc);pc.now=0;settle(e,pc);check(!wcscmp(e.id,pc.devices[0].id),"following resumes");
    pc.now=-1;settle(e,pc);check(!wcscmp(e.id,pc.devices[0].id),"no device at all changes nothing");pc.now=0;

    // Something new is plugged in. The window goes there too, and nothing is lost on the way back.
    pc.now=2;settle(e,pc);e.status(text);
    check(!e.linked && !wcscmp(e.device,L"Dock & Monitor") && wcsstr(text,L"isn’t set up on Dock & Monitor"),"a new device shows that it needs setting up");
    pc.now=0;settle(e,pc);check(e.linked && e.curve.settings().is(late) && holds(pc,0,late),"and going back finds the sound as it was");

    // The headphones drop out in the middle of an edit.
    pc.devices[0].connected=false;
    e.curve.nudge(0,1,false);e.edited();e.apply();
    const Settings lost=e.curve.settings();
    e.status(text);check(!e.linked && e.rejected && wcsstr(text,L"Lost touch"),"a lost device is reported");
    settle(e,pc);check(e.rejected,"still gone");
    pc.devices[0].connected=true;settle(e,pc);
    check(e.linked && !e.rejected && holds(pc,0,lost),"it comes back by itself and finishes the edit");

    // Another window, such as the older editor, changes the same device.
    BYTE data[BytesMax];
    const unsigned n=encode(electronic,data);
    memcpy(pc.devices[0].sound,data,n);pc.devices[0].size=n;
    e.curve.nudge(0,-1,false);e.edited();
    const Settings mine=e.curve.settings();
    e.apply();
    check(e.linked && e.curve.settings().is(electronic) && e.undo(false) && e.curve.settings().is(mine),"a clash shows the newer sound and keeps yours in Undo");
    e.apply();check(holds(pc,0,mine),"and Undo puts yours back");
    memcpy(pc.devices[0].sound,data,n);pc.devices[0].size=n;
    check(e.refresh() && e.curve.settings().is(electronic) && !e.refresh(),"coming back to the window shows the newest sound");
    memcpy(pc.devices[0].sound,"WHAT",4);e.refresh();e.status(text);
    const int writes=pc.writes;
    e.choosePreset(Warm);settle(e,pc);
    check(e.stuck && !e.linked && wcsstr(text,L"left it alone") && pc.writes==writes,"an unknown sound is never overwritten");
    pc.devices[0].size=0;

    // A device without Phase is a preview until it is set up.
    pc.now=2;settle(e,pc);e.status(text);
    check(!e.linked && wcsstr(text,L"isn’t set up on Dock & Monitor") && !e.canToggle(),"a device without Phase is a preview");
    e.choosePreset(Warm);check(pc.writes==writes,"a preview writes nothing");
    pc.devices[2].ready=true;settle(e,pc);check(e.linked && !wcscmp(e.id,pc.devices[2].id) && !e.enabled,"setup from elsewhere is noticed");
    pc.devices[2].ready=false;settle(e,pc);check(!e.linked,"so is removal");

    // Older versions turned a boost down by themselves. Opening it gives the volume back.
    static const double past[]={-6.3,-3};
    for(double was:past) {
        Settings old;old.count=1;old.bands[0]={1000,6,1};old.manual=true;old.preamp=was;
        clear();
        const unsigned m=encode(old,pc.devices[1].sound);pc.devices[1].size=m;
        pc.now=1;
        Editor& newer=fresh(pc);
        check(newer.linked && !newer.curve.manual && newer.volume()==0 && holds(pc,1,newer.curve.settings()),"an older sound gets its volume back");
    }
    (void)warm;
    puts("PASS switching, following, reconnecting, clashes, unknown data and setup");
}
// Swap files with the C# editor. See Compare.ps1.
static void hex(FILE* f,const wchar_t* name,const Settings& s) {
    BYTE data[BytesMax];
    const unsigned n=encode(s,data);
    fprintf(f,"%ls ",name);
    for(unsigned i=0;i<n;++i)fprintf(f,"%02X",data[i]);
    fputc('\n',f);
}
static Settings mixture(unsigned seed) {
    const auto next=[&](double low,double high){seed=seed*1664525u+1013904223u;return low+(high-low)*(seed>>8)/16777216.;};
    Settings s;
    s.count=1+unsigned(next(0,15.999));
    // Round values land exactly on the steps of the automatic volume, where a last-bit difference would show.
    const bool tidy=next(0,1)<.5;
    for(unsigned i=0;i<s.count;++i) {
        Band b={20*pow(1000,next(0,1)),next(-12,12),next(.25,10)};
        if(tidy)b={clamp(round(b.hz),20,20000),round(b.db*2)/2,clamp(round(b.q*4)/4,.25,10)};
        s.bands[i]=b;
    }
    if(next(0,1)<.3){s.manual=true;s.preamp=round(next(-24,6)*10)/10+0.;}
    return s;
}
static void give() {
    Library l;
    Draft d;
    clear();
    check(l.open(folder),"open");
    wchar_t name[NameMax],path[MAX_PATH];
    swprintf(path,MAX_PATH,L"%ls\\from-native.txt",folder);
    FILE* f=_wfopen(path,L"w");
    check(f!=nullptr,"list");
    for(unsigned i=0;i<200;++i) {
        const Settings s=mixture(i*7919+3);
        swprintf(name,NameMax,L"Sound%u",i);
        check(l.save(name,s,nullptr)==Library::Saved::Ok,"save");
        hex(f,name,s);
    }
    d.now.current=mixture(5);d.now.kept=true;d.now.saved=mixture(6);copy(d.now.name,L"Caf\u00e9 \U0001F3A7");d.now.selected=0;
    d.hasOther=true;d.other.current=mixture(7);d.other.selected=0;d.isB=true;d.bypassed=true;
    check(l.remember(nullptr,d),"session");
    hex(f,L"Session",d.now.current);hex(f,L"Kept",d.now.saved);hex(f,L"Other",d.other.current);
    fclose(f);
}
static void receive() {
    Library l;
    Shelf shelf;
    Draft d;
    wchar_t path[MAX_PATH],name[NameMax];
    static char line[2048];
    check(l.open(folder) && l.read(shelf)==Kept::Ok && shelf.count==201,"read the C# editor's sounds");
    check(l.restore(nullptr,d)==Kept::Ok && d.hasOther && d.isB && d.bypassed && !wcscmp(d.now.name,L"Caf\u00e9 \U0001F3A7") && d.now.kept,"read the C# editor's session");
    swprintf(path,MAX_PATH,L"%ls\\from-managed.txt",folder);
    FILE* f=_wfopen(path,L"r");
    unsigned seen=0;
    check(f!=nullptr,"list");
    while(fgets(line,sizeof line,f)) {
        char* space=strchr(line,' ');
        check(space!=nullptr,"line");*space=0;
        MultiByteToWideChar(CP_UTF8,0,line,-1,name,NameMax);
        const Entry* e=shelf.find(name);
        const Settings& s=!strcmp(line,"Session")?d.now.current:!strcmp(line,"Kept")?d.now.saved:!strcmp(line,"Other")?d.other.current:e?e->sound:d.now.current;
        BYTE data[BytesMax];
        const unsigned n=encode(s,data);
        for(unsigned i=0;i<n;++i){char two[3];snprintf(two,3,"%02X",data[i]);check(!strncmp(space+1+2*i,two,2),"the same bytes from both editors");}
        ++seen;
    }
    fclose(f);
    check(seen==204,"every sound");
    DeleteFileW(path);
    swprintf(path,MAX_PATH,L"%ls\\from-native.txt",folder);DeleteFileW(path);
    clear();
    puts("PASS 201 sounds and a session, both ways, byte for byte with the C# editor");
}
static void flattening() {
    clear();
    Pretend pc;
    Editor& e=fresh(pc);
    check(!e.canFlatten(),"nothing to clear at first");
    e.choosePreset(Warm);e.saveAs(L"Films",true);
    const Settings films=e.curve.settings();
    e.compare(true);e.choosePreset(Electronic);
    const Settings other=e.curve.settings();
    e.compare(false);
    check(e.canFlatten(),"a saved sound can be cleared");
    e.flatten();
    check(!wcscmp(e.title(),L"Flat") && !e.canFlatten() && e.canUndoNotice && !e.enabled && holds(pc,0,e.curve.settings())==false,"one click is flat, on the device too");
    check(e.undo(false) && e.kept && !wcscmp(e.title(),L"Films") && e.clean() && e.curve.settings().is(films),"Undo brings back the sound and its name");
    e.apply();check(holds(pc,0,films),"and the device plays it");
    check(e.undo(true) && !e.kept && !wcscmp(e.title(),L"Flat"),"Redo clears both, so saving can't put flat over Films");e.apply();
    check(e.undo(false) && e.kept && !wcscmp(e.name,L"Films"),"and back again");e.apply();
    e.flatten();e.curve.nudge(0,1,false);e.edited();e.apply();
    check(e.undo(false) && !e.kept && e.undo(false) && e.curve.settings().is(films),"after another edit the sound still comes back");e.apply();
    e.chooseSaved({L"Films",films});e.flatten();e.saveAs(L"Nothing",true);
    check(!e.canFlatten() && e.undo(false) && !wcscmp(e.name,L"Nothing"),"a name given since is not replaced");e.apply();
    e.compare(true);check(e.curve.settings().is(other),"B was never touched");
    e.curve.volume(-5);e.edited();e.flatten();check(e.volume()==0 && e.curve.settings().flat(),"the volume goes back too");

    // Devices that are switched off. Only those with a sound of their own are worth listing.
    static Devices d;
    e.choosePreset(Warm);e.saveDraft();
    e.show(pc.devices[1].id);
    pc.devices[0].connected=pc.devices[1].connected=false;
    pc.list(d);check(d.count==3 && !d.list[0].away && d.list[1].away && d.list[2].away,"connected ones come first");
    e.sift(d);check(d.count==2 && !wcscmp(d.list[1].id,pc.devices[0].id) && d.list[1].away,"one never used is left out");
    copy(pc.devices[2].name,pc.devices[0].name);
    pc.list(d);e.sift(d);check(d.count==1 && !d.list[0].away,"and so is an old copy of one that is connected");
    puts("PASS one click to flat, and devices that are switched off");
}
// Paired again, or in another USB port, the same headphones can come back under a new ID.
static void returning() {
    wchar_t text[TextMax];
    const auto again=[](Pretend& pc,int was,int is){copy(pc.devices[is].name,pc.devices[was].name);pc.devices[was].connected=false;pc.devices[is].ready=true;pc.now=is;};
    clear();
    Pretend pc;
    Editor& e=fresh(pc);
    e.choosePreset(Warm);e.saveAs(L"Films",true);
    const Settings films=e.curve.settings();
    e.compare(true);e.choosePreset(Electronic);const Settings other=e.curve.settings();e.compare(false);e.saveDraft();
    again(pc,0,2);settle(e,pc);e.status(text);
    check(!wcscmp(e.id,pc.devices[2].id) && e.linked && e.enabled && holds(pc,2,films) && e.kept && !wcscmp(e.title(),L"Films") && e.clean(),"the same headphones get their sound and its name back");
    check(e.returned && wcsstr(text,L"with the sound it had before"),"and the window says so");
    e.compare(true);check(e.curve.settings().is(other),"B comes along");e.compare(false);
    e.flatten();e.saveDraft();
    Editor& later=fresh(pc);
    check(!later.returned && !later.enabled && !later.curve.settings().shaped(),"once cleared, it stays cleared");
    pc.devices[0].connected=true;pc.devices[2].connected=false;pc.now=0;settle(later,pc);
    check(later.curve.settings().is(films) && holds(pc,0,films),"the old one keeps its own");

    // It also works when the app opens after the device came back.
    clear();
    Pretend next;
    Editor& f=fresh(next);
    f.choosePreset(Electronic);const Settings electronic=f.curve.settings();f.saveDraft();
    again(next,0,2);
    Editor& reopened=fresh(next);
    check(reopened.returned && holds(next,2,electronic),"opening the app later does the same");

    // The latest sound wins when there are two old ones.
    clear();
    Pretend many;
    copy(many.devices[1].name,many.devices[0].name);
    Editor& g=fresh(many);
    g.choosePreset(Warm);g.saveDraft();Sleep(20);
    g.show(many.devices[1].id);g.choosePreset(Clarity);const Settings clarity=g.curve.settings();g.saveDraft();
    many.devices[1].connected=false;again(many,0,2);
    Editor& latest=fresh(many);
    check(latest.returned && holds(many,2,clarity),"the latest of several is used");

    // What must never bring a sound along.
    const auto nothing=[&](auto&& change,const char* what) {
        clear();
        Pretend p;
        Editor& h=fresh(p);
        h.choosePreset(Warm);h.saveDraft();
        again(p,0,2);change(p,h);
        const int writes=p.writes;
        Editor& i=fresh(p);
        check(!i.returned && p.writes==writes,what);
    };
    nothing([](Pretend& p,Editor&){p.devices[0].connected=true;},"two of the same, side by side, are two devices");
    nothing([](Pretend& p,Editor&){copy(p.devices[2].name,L"Headphones (Another)");},"another name is another device");
    nothing([](Pretend& p,Editor& h){p.devices[0].connected=true;h.toggle();h.saveDraft();check(h.bypassed,"EQ off");p.devices[0].connected=false;},"EQ that was off stays off");
    nothing([](Pretend& p,Editor&){p.devices[2].ready=false;},"a device without Phase is left alone");
    nothing([](Pretend& p,Editor&){Settings s;s.count=1;s.bands[0]={1000,4,1};p.devices[2].size=encode(s,p.devices[2].sound);},"a sound already on it is left alone");
    puts("PASS a device that Windows takes for a new one gets its old sound back");
}
static void updates() {
#define PHASE_ENTRY(v) "<entry><id>tag:github.com,2008:Repository/1500957910/" v "</id></entry>"
    Version v;
    const auto is=[&](unsigned a,unsigned b,unsigned c){return v.part[0]==a && v.part[1]==b && v.part[2]==c;};
    check(newestIn("<id>tag:github.com,2008:https://github.com/x/releases</id>" PHASE_ENTRY("0.7.2"),v) && is(0,7,2),"the newest release is found");
    check(newestIn(PHASE_ENTRY("0.9.9") PHASE_ENTRY("0.10.0") PHASE_ENTRY("v0.7.3"),v) && is(0,10,0),"ten comes after nine, in any order");
    check(newestIn(PHASE_ENTRY("nightly") PHASE_ENTRY("9.9") PHASE_ENTRY("9.9.9-test") PHASE_ENTRY("9.9.99999999") PHASE_ENTRY("0.7.3"),v) && is(0,7,3),"other tags are ignored");
    check(newestIn(PHASE_ENTRY("0.7.3") "&lt;id>tag:github.com,2008:Repository/1/9.9.9</id>",v) && is(0,7,3),"release notes can't pose as a version");
    static const char* const broken[]={"","<html>Sorry</html>","<id>tag:github.com,2008:Repository/","<id>tag:github.com,2008:Repository/1","<id>tag:github.com,2008:Repository/1/",
        "<id>tag:github.com,2008:Repository/1/v","<id>tag:github.com,2008:Repository/1/0.","<id>tag:github.com,2008:Repository/1/0.7.","<id>tag:github.com,2008:Repository/1/0.7.3"};
    for(const char* b:broken)check(!newestIn(b,v),"a cut-off or wrong page says nothing");
    Version a,b;
    a.part[1]=7;a.part[2]=3;b=a;check(!a.above(b),"the same version is not newer");b.part[2]=2;check(a.above(b) && !b.above(a),"an older one isn't either");
    puts("PASS finding the newest version, and ignoring everything else");
}
int main(int count,char** words) {
    check(count>1,"a folder for test files");
    MultiByteToWideChar(CP_ACP,0,words[1],-1,folder,MAX_PATH);
    CreateDirectoryW(folder,nullptr);
    if(count>2){if(!strcmp(words[2],"give"))give();else receive();return 0;}
    maths();ours();gestures();adding();volumes();shelving();pasting();saving();editing();comparing();devices();flattening();returning();updates();
    clear();
    return 0;
}
