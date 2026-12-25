#pragma once
#include <wctype.h>
#include "library.h"

// Phase's own menu: what is on it, where it goes and what the keyboard does. It is drawn
// inside the window by app.cpp, so it always looks like the rest of Phase.
namespace phase {
struct Row {
    int cmd;
    bool enabled,ticked;
    bool more;   // Has a page of its own, for example to rename a saved sound.
    bool rule;   // A line above it.
    bool drawn;  // Has a small picture of its sound.
    wchar_t text[160],keys[24];
    static constexpr unsigned Steps=24;
    float shape[Steps+1]; // From -1 to 1. The volume is left out, as it isn't part of the shape.

    static constexpr double Tall=4; // This many dB fill the picture. Anything taller is scaled to fit.
    void draw(const Settings& s) {
        Profile p={s.count,0,{}};
        Plan plan;
        if(!s.valid())return;
        memcpy(p.bands,s.bands,sizeof(Band)*s.count);
        if(!prepare(plan,p,GraphRate))return;
        double line[Steps+1],most=Tall;
        for(unsigned i=0;i<=Steps;++i) {
            line[i]=0;
            for(unsigned k=0;k<plan.count;++k)line[i]+=decibels(plan.filters[k],20*pow(1000,double(i)/Steps),GraphRate);
            most=fmax(most,fabs(line[i]));
        }
        for(unsigned i=0;i<=Steps;++i)shape[i]=float(line[i]/most);
        drawn=true;
    }
};
struct Menu {
    static constexpr unsigned Most=SavedMax+48;
    static constexpr double High=24,Gap=7,Edge=3,Indent=12;
    static constexpr double Shape=44,More=30; // A sound's picture, and the button for its own page.
    Row rows[Most];
    unsigned count=0;       // 0 is closed.
    int owner=0,page=-1;    // The control it belongs to. The saved sound a page is about.
    int current=-1;         // Under the mouse, or chosen with the keyboard.
    bool point=false;       // Opened where the mouse was, not under a button.
    Box from={},at={};
    double wide=0,scroll=0;
    bool line=false;
    unsigned pinned=0;      // How many rows at the end stay put while the rest scrolls.

    void clear(){count=pinned=0;current=page=-1;scroll=0;line=false;}
    // "Save\tCtrl+S" shows the keys on the right.
    Row& add(int cmd,const wchar_t* text,bool enabled=true,bool ticked=false) {
        Row& r=rows[count<Most?count++:Most-1];
        r=Row();
        r.cmd=cmd;r.enabled=enabled;r.ticked=ticked;r.rule=line && count>1;
        copy(r.text,text);
        if(wchar_t* tab=wcschr(r.text,L'\t')){copy(r.keys,tab+1);*tab=0;}
        line=false;
        return r;
    }
    void rule(){line=true;}
    double top(unsigned row) const {
        double y=0;
        for(unsigned i=0;i<=row && i<count;++i)y+=(i?High:0)+(rows[i].rule?Gap:0);
        return y;
    }
    double tall() const {return count?top(count-1)+High:0;}
    bool stays(unsigned row) const {return row+pinned>=count;}
    // Where the pinned rows and the line above them begin.
    double split() const {
        const double all=at.y+at.h-Edge;
        return pinned?all-(tall()-top(count-pinned))-(rows[count-pinned].rule?Gap:0):all;
    }
    // Below its button if it fits, or above it. Never outside the window.
    void place(double width,double height) {
        const double full=tall()+2*Edge,room=height-16;
        at.w=fmin(fmax(wide,170),width-16);
        at.h=fmin(full,room);
        if(point)at.y=fmin(from.y,height-8-at.h);
        else {
            const double below=height-8-(from.y+from.h+4),above=from.y-4-8;
            const bool under=full<=below || below>=above;
            at.h=fmin(full,under?below:above);
            at.y=under?from.y+from.h+4:from.y-4-at.h;
        }
        at.x=fmax(8,fmin(from.x,width-8-at.w));
        at.y=fmax(8,at.y);
        scroll=clamp(scroll,0,fmax(0,full-at.h));
    }
    Box box(unsigned row) const {
        return {at.x+Edge,stays(row)?at.y+at.h-Edge-tall()+top(row):at.y+Edge+top(row)-scroll,at.w-2*Edge,High};
    }
    void reveal(int row) {
        if(row<0 || row>=int(count) || stays(unsigned(row)))return;
        const double y=top(unsigned(row)),view=split()-at.y-Edge;
        if(y<scroll)scroll=row?y-Gap:0;
        else if(y+High>scroll+view)scroll=y+High-view;
    }
    // The next row that can be chosen, round the ends.
    bool move(int way) {
        for(unsigned k=1;k<=count;++k) {
            const int i=((current<0?(way>0?-1:0):current)+way*int(k)+int(count)*2)%int(count);
            if(rows[i].enabled){current=i;return true;}
        }
        return false;
    }
    bool letter(wchar_t c) {
        for(unsigned k=1;k<=count;++k) {
            const int i=(current+int(k))%int(count);
            if(rows[i].enabled && wchar_t(towupper(rows[i].text[0]))==c){current=i;return true;}
        }
        return false;
    }
    // Pictures line up in one column, clear of the button when any row has one.
    double aside() const {for(unsigned i=0;i<count;++i)if(rows[i].more)return More;return 10;}
    int ticked() const {for(unsigned i=0;i<count;++i)if(rows[i].ticked)return int(i);return -1;}
};
}
