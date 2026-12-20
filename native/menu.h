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
    wchar_t text[160],keys[24];
};
struct Menu {
    static constexpr unsigned Most=SavedMax+48;
    static constexpr double High=30,Gap=9,Edge=5;
    Row rows[Most];
    unsigned count=0;       // 0 is closed.
    int owner=0,page=-1;    // The control it belongs to. The saved sound a page is about.
    int current=-1;         // Under the mouse, or chosen with the keyboard.
    bool point=false;       // Opened where the mouse was, not under a button.
    Box from={},at={};
    double wide=0,scroll=0;
    bool line=false;

    void clear(){count=0;current=page=-1;scroll=0;line=false;}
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
    Box box(unsigned row) const {return {at.x+Edge,at.y+Edge+top(row)-scroll,at.w-2*Edge,High};}
    void reveal(int row) {
        if(row<0 || row>=int(count))return;
        const double y=top(unsigned(row)),view=at.h-2*Edge;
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
    int ticked() const {for(unsigned i=0;i<count;++i)if(rows[i].ticked)return int(i);return -1;}
};
}
