#pragma once
#include <string.h>
#include "../audio/engine.h"

// The graph's state and gestures, without a window. Distances are in DIPs.
// The line comes from the engine's own filters, so it cannot drift from the sound.
namespace phase {
constexpr unsigned GraphRate=48000;
struct Point { double x,y; };
struct Box {
    double x,y,w,h;
    bool has(Point p) const {return p.x>=x && p.x<=x+w && p.y>=y && p.y<=y+h;}
};
inline double clamp(double v,double low,double high){return v<low?low:v>high?high:v;}
inline Band clamp(Band b){return {clamp(b.hz,20,20000),clamp(b.db,-12,12),clamp(b.q,.25,10)};}
inline bool same(Band a,Band b){return a.hz==b.hz && a.db==b.db && a.q==b.q;}

// What one prepared filter does to a steady tone.
inline double decibels(const Section& f,double hz,double rate) {
    const double s=sin(3.141592653589793*hz/rate),p=4*s*s;
    const auto power=[p](double a,double b,double c){
        const double dc=a+b+c;
        return dc*dc-p*(a*b+4*a*c+b*c)+p*p*a*c;
    };
    return 10*log10(power(f.b0,f.b1,f.b2)/power(1,f.b1,f.a2));
}

// A whole sound: the dots and the overall volume, which is 0 until someone chooses one.
struct Settings {
    unsigned count=0;
    bool manual=false;
    double preamp=0;
    Band bands[MaxBands]={};
    bool valid() const {
        if(count>MaxBands || (manual && !(preamp>=-24 && preamp<=6)))return false;
        for(unsigned i=0;i<count;++i)if(!same(bands[i],clamp(bands[i])))return false;
        return true;
    }
    bool flat() const {
        for(unsigned i=0;i<count;++i)if(bands[i].db!=0)return false;
        return true;
    }
    bool shaped() const {return (manual && preamp!=0) || !flat();}
    bool sameBands(const Settings& s) const {
        if(count!=s.count)return false;
        for(unsigned i=0;i<count;++i)if(!same(bands[i],s.bands[i]))return false;
        return true;
    }
    bool is(const Settings& s) const {return manual==s.manual && (!manual || preamp==s.preamp) && sameBands(s);}
};

// Boosts play at full strength. The engine's limiter catches the peaks that would distort.
inline double gain(const Settings& s){return s.manual?s.preamp:0;}
// The tallest boost plus a margin, in tenths of a dB. Up to 0.1.0.21 the volume dropped by
// this to make room, and Windows still holds those numbers. The C# editor wrote some of
// them, so the arithmetic must agree to the last bit. No fused multiply here.
inline int peakTenths(const Settings& s) {
#pragma clang fp contract(off)
    bool boost=false;
    for(unsigned i=0;i<s.count;++i)boost|=s.bands[i].db>0;
    if(!boost)return 0;
    constexpr double pi=3.14159265358979323846;
    static const unsigned rates[]={44100,48000,96000};
    double gain[MaxBands],peak=0;
    for(unsigned i=0;i<s.count;++i)gain[i]=pow(10,s.bands[i].db/20);
    for(unsigned rate:rates) {
        double centre[MaxBands];
        for(unsigned i=0;i<s.count;++i)centre[i]=tan(pi*s.bands[i].hz/rate);
        for(unsigned j=0;j<s.count+513;++j) {
            const double hz=j<s.count?s.bands[j].hz:20*pow(1000,(j-s.count)/512.),t=tan(pi*hz/rate);
            double db=0;
            for(unsigned i=0;i<s.count;++i) {
                const double ratio=t/centre[i],x=s.bands[i].q*(ratio-1/ratio);
                db+=10*log10((x*x+gain[i])/(x*x+1/gain[i]));
            }
            if(db>peak)peak=db;
        }
    }
    return peak>0?int(ceil(10*peak+3)):0;
}
// The volume for a program with no limiter. It leaves the first 3 dB of boost alone.
inline double room(const Settings& s){const int t=33-peakTenths(s);return t<0?t/10.:0;}
// True for a volume an older version chose by itself. Until 0.1.0.15 it was the whole peak.
inline bool oldAutomatic(const Settings& s) {
    const int t=peakTenths(s);
    return s.preamp==room(s) || s.preamp==(t?-t/10.:0);
}

struct Curve {
    static constexpr unsigned Steps=360;
    Band bands[MaxBands]={};
    unsigned count=0;
    int selected=-1;
    bool manual=false;
    double preamp=0;
    Box area={0,0,1,1};
    double range=12, line[Steps+1]={};
    bool dragging=false, sideways=false, pulling=false;

    Settings settings() const {
        Settings s;
        s.count=count;s.manual=manual;s.preamp=manual?preamp:0;
        memcpy(s.bands,bands,sizeof(Band)*count);
        return s;
    }
    bool load(const Settings& s) {
        Profile next={s.count,0,{}};
        Plan ready;
        if(!s.valid())return false;
        memcpy(next.bands,s.bands,sizeof(Band)*s.count);
        if(!prepare(ready,next,GraphRate))return false;
        memcpy(bands,s.bands,sizeof(Band)*s.count);
        count=s.count;manual=s.manual;preamp=s.manual?s.preamp:0;
        // The ten-band flat sound starts on the voices, not on the last treble dot.
        selected=count==10 && bands[5].hz==1000?5:int(count)-1;
        dragging=pulling=false;
        changed();
        return true;
    }
    bool load(const Band* from,unsigned n) {
        Settings s;
        if(n>MaxBands)return false;
        s.count=n;memcpy(s.bands,from,sizeof(Band)*n);
        return load(s);
    }
    double at(double hz) const {
        double db=0;
        for(unsigned i=0;i<plan.count;++i)db+=decibels(plan.filters[i],hz,GraphRate);
        return db;
    }
    // One dot's own share of the curve.
    double alone(unsigned i,double hz) const {
        Profile p={1,0,{bands[i]}};
        Plan one;
        return prepare(one,p,GraphRate) && one.count?decibels(one.filters[0],hz,GraphRate):0;
    }
    double x(double hz) const {return area.x+area.w*log10(hz/20)/3;}
    double hz(double px) const {return 20*pow(1000,clamp((px-area.x)/area.w,0,1));}
    double y(double db) const {return area.y+area.h*(1-db/range)/2;}
    Point handle(unsigned i) const {return {x(bands[i].hz),y(at(bands[i].hz))};}
    int hit(Point p) const {
        int found=-1;
        double best=14*14;
        for(unsigned i=0;i<count;++i) {
            const Point h=handle(i);
            const double d=(h.x-p.x)*(h.x-p.x)+(h.y-p.y)*(h.y-p.y);
            if(d<best || (d==best && int(i)==selected)){best=d;found=int(i);}
        }
        return found;
    }
    // The line itself, clear of any dot. Pulling it makes a new one.
    bool onLine(Point p) const {
        return count<MaxBands && p.x>=area.x && p.x<=area.x+area.w && hit(p)<0 && fabs(y(at(hz(p.x)))-p.y)<=9;
    }
    // True when a drag or a pull may begin. A press elsewhere selects the nearest pitch.
    bool press(Point p,bool twice,bool precise,bool alongPitch) {
        if(dragging || pulling)return false;
        const int h=hit(p);
        if(h<0) {
            const int was=selected;
            if(area.has(p) && count) {
                selected=0;
                for(unsigned i=1;i<count;++i)
                    if(fabs(x(bands[i].hz)-p.x)<fabs(x(bands[selected].hz)-p.x))selected=int(i);
            }
            if(twice || !onLine(p))return false;
            // Nothing is added until the line has really been pulled.
            before=settings();chosen=was;anchor=last=p;fine=precise;
            return pulling=true;
        }
        before=settings();chosen=selected;
        selected=h;start=bands[h];
        if(twice){set({start.hz,0,start.q});return false;}
        // The direction is fixed on the press. Shift can still change mid-drag.
        sideways=alongPitch;fine=precise;anchor=last=p;moved=false;
        return dragging=true;
    }
    bool drag(Point p,bool precise) {
        if(pulling) {
            if(fabs(anchor.y-p.y)<5)return false;
            pulling=false;
            if(!add(hz(anchor.x)))return false;
            start=bands[selected];sideways=false;fine=precise;moved=true;last=anchor;dragging=true;
        }
        if(!dragging)return false;
        if(moved && precise!=fine){anchor=last;start=bands[selected];}
        fine=precise;
        double distance=sideways?p.x-anchor.x:anchor.y-p.y;
        if(!moved && fabs(distance)<3)return false;
        moved=true;last=p;
        if(fine)distance*=.15;
        Band next=start;
        // Clamp before pow. A drag far outside the window must not overflow.
        if(sideways)next.hz*=pow(1000,clamp(distance/area.w,-2,2));
        else next.db+=2*range*distance/area.h;
        return set(next);
    }
    // The scale holds still under a moving dot and settles afterwards.
    void release() {
        pulling=false;
        if(!dragging)return;
        dragging=false;
        if(moved)changed();
    }
    // Escape puts back the sound from before the press.
    void cancel() {
        if(dragging)load(Settings(before));
        if(dragging || pulling || chosen>=0)selected=chosen;
        dragging=pulling=false;
    }
    bool wheel(Point p,double notches) {
        if(dragging || pulling)return false;
        const int h=hit(p);
        if(h>=0)selected=h;
        if(selected<0)return false;
        Band next=bands[selected];
        next.q*=pow(1.15,clamp(notches,-20,20));
        return set(next);
    }
    bool nudge(int pitch,int loudness,bool precise,int sharpness=0) {
        if(dragging || pulling || selected<0)return false;
        const double step=precise?.1:.5;
        Band next=bands[selected];
        next.db+=loudness*step;
        next.hz*=pow(2,pitch*step/6);
        next.q*=pow(1.15,sharpness*(precise?.2:1));
        return set(next);
    }
    // The next dot along the graph, or the outermost one that way. -1 when there is none.
    // Dots can be dragged past each other, so their order in the list says nothing.
    int beside(int way,bool outermost=false) const {
        const auto after=[&](int a,int b){return bands[a].hz!=bands[b].hz?bands[a].hz>bands[b].hz:a>b;};
        int best=-1;
        for(int i=0;i<int(count);++i) {
            if(!outermost && selected>=0 && (i==selected || after(i,selected)!=(way>0)))continue;
            if(best<0 || after(i,best)==(outermost?way>0:way<0))best=i;
        }
        return best;
    }
    // A new dot is flat, so adding one never changes the sound by itself.
    // Without a pitch it goes in the widest gap.
    bool add(double frequency=0) {
        if(count>=MaxBands)return false;
        double f=frequency?frequency:1000;
        if(!frequency && count) {
            double edges[MaxBands+2]={20};
            unsigned n=1,gap=1;
            for(unsigned i=0;i<count;++i)edges[n++]=bands[i].hz;
            edges[n++]=20000;
            for(unsigned i=1;i<n;++i)for(unsigned j=i;j && edges[j]<edges[j-1];--j){const double t=edges[j];edges[j]=edges[j-1];edges[j-1]=t;}
            for(unsigned i=2;i<n;++i)if(edges[i]/edges[i-1]>edges[gap]/edges[gap-1])gap=i;
            f=sqrt(edges[gap]*edges[gap-1]);
        }
        f=clamp(round(f*10)/10,20,20000);
        unsigned i=0;
        while(i<count && bands[i].hz<=f)++i;
        memmove(bands+i+1,bands+i,sizeof(Band)*(count-i));
        bands[i]={f,0,1};++count;selected=int(i);
        changed();
        return true;
    }
    bool remove(int i) {
        if(dragging || pulling || i<0 || i>=int(count))return false;
        memmove(bands+i,bands+i+1,sizeof(Band)*(count-unsigned(i)-1));
        --count;
        if(selected>i || selected>=int(count))--selected;
        changed();
        return true;
    }
    // Flat dots do nothing. Clearing them leaves the sound alone.
    unsigned removeFlat() {
        unsigned kept=0;
        if(dragging || pulling)return 0;
        for(unsigned i=0;i<count;++i)if(bands[i].db!=0)bands[kept++]=bands[i];
        const unsigned gone=count-kept;
        if(gone){count=kept;selected=int(kept)-1;changed();}
        return gone;
    }
    // False when the value is out of range or nothing changed.
    bool replace(Band next) {
        if(dragging || pulling || selected<0 || !same(next,clamp(next)))return false;
        return set(next);
    }
    bool volume(double db) {
        db=round(db*10)/10+0.; // Never -0, which would be saved as a different sound.
        if(!(db>=-24 && db<=6) || db==preamp)return false;
        manual=db!=0;preamp=db;
        return true;
    }
private:
    Plan plan={1,0,{}};
    Band start={};
    Settings before;
    int chosen=-1;
    Point anchor={},last={};
    bool fine=false, moved=false;

    bool set(Band next) {
        next=clamp(next);
        if(same(next,bands[selected]))return false;
        bands[selected]=next;
        changed();
        return true;
    }
    void changed() {
        Profile now={count,0,{}};
        for(unsigned i=0;i<count;++i)now.bands[i]=bands[i];
        prepare(plan,now,GraphRate);
        double peak=0;
        for(unsigned i=0;i<=Steps;++i) {
            line[i]=at(20*pow(1000,double(i)/Steps));
            peak=fmax(peak,fabs(line[i]));
        }
        // Rounding must not push a full 12 dB boost onto a taller scale.
        if(!dragging)range=fmax(12,6*ceil((peak-1e-6)/6));
    }
};
}
