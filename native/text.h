#pragma once
#include <wctype.h>
#include "library.h"

// A sound as text, in Equalizer APO's format. Headphone corrections such as AutoEq's are
// shared this way, and a copy doubles as a backup.
namespace phase {
struct Pasted { bool ok=false; Settings sound; wchar_t why[TextMax]={}; };

// Programs that read this have no limiter, so boosts still need room there.
template<size_t N> int writeText(const Settings& s,wchar_t (&out)[N]) {
    static const wchar_t* const kinds[]={L"PK",L"LSC",L"HSC"};
    int n=swprintf(out,N,L"Preamp: %.1f dB\r\n",s.manual?s.preamp:room(s));
    for(unsigned i=0;i<s.count;++i)n+=swprintf(out+n,N-size_t(n),L"Filter: ON %ls Fc %.2f Hz Gain %.2f dB Q %.3f\r\n",
        kinds[s.bands[i].kind],s.bands[i].hz,s.bands[i].db,s.bands[i].q);
    return n;
}

class TextReader {
    const wchar_t* at;
    wchar_t word[40]={};
    static bool is(const wchar_t* a,const wchar_t* b){return !_wcsicmp(a,b);}
    bool next() { // The next word on this line.
        while(*at==L' ' || *at==L'\t' || *at==0xA0)++at;
        size_t n=0;
        while(*at && *at!=L'\r' && *at!=L'\n' && *at!=L' ' && *at!=L'\t' && *at!=0xA0){if(n<39)word[n++]=*at;++at;}
        word[n]=0;
        return n>0;
    }
    void line(){while(*at && *at!=L'\n')++at;if(*at)++at;}
    // "105", "-2.5", "−2,5" and "1,000". The same in every language.
    static bool number(const wchar_t* s,double& v) {
        char clean[40];
        unsigned n=0;
        for(;*s;++s) {
            if(n>38)return false;
            if(*s==L',') {
                if(iswdigit(s[1]) && iswdigit(s[2]) && iswdigit(s[3]) && !iswdigit(s[4]))continue;
                clean[n++]='.';
            } else if(*s==0x2212)clean[n++]='-';
            else if(*s<128 && strchr("+-.0123456789",char(*s)))clean[n++]=char(*s);
            else return false;
        }
        clean[n]=0;
        char* end;
        v=strtod(clean,&end);
        return n && !*end && isfinite(v);
    }
    enum Line { Done, Off, Strange };
    Line filter(Band& b) {
        // "Filter 1:" has already been read up to the colon.
        if(!next())return Strange;
        if(is(word,L"OFF"))return Off;
        if(!is(word,L"ON") || !next())return Strange;
        if(is(word,L"None"))return Off;
        static const wchar_t* const names[]={L"PK",L"PEQ",L"LSC",L"LS",L"LSQ",L"HSC",L"HS",L"HSQ"};
        static const unsigned kinds[]={Bell,Bell,Low,Low,Low,High,High,High};
        int found=-1;
        for(int i=0;i<8;++i)if(is(word,names[i]))found=i;
        if(found<0)return Strange;
        const bool plain=found==3 || found==6; // LS and HS measure the pitch differently unless they give a Q.
        bool hz=false,db=false,q=false;
        b={0,0,0,kinds[found]};
        while(next()) {
            double* to=is(word,L"Fc")?&b.hz:is(word,L"Gain")?&b.db:is(word,L"Q")?&b.q:nullptr;
            if(!to) {
                if(is(word,L"Hz") || is(word,L"dB"))continue;
                return Strange; // A width in octaves or a slope, for example.
            }
            if(!next() || !number(word,*to))return Strange;
            (to==&b.hz?hz:to==&b.db?db:q)=true;
        }
        if(!hz || !db || (!q && (b.kind==Bell || plain)))return Strange;
        if(!q)b.q=.7;
        return Done;
    }
public:
    explicit TextReader(const wchar_t* text):at(text){}
    void read(Pasted& out) {
        Settings& s=out.sound;
        out=Pasted();
        double preamp=0;
        unsigned moved=0;
        if(*at==0xFEFF)++at;
        for(;*at;line()) {
            if(!next() || word[0]==L'#')continue;
            const wchar_t* colon=wcschr(word,L':');
            wchar_t what[40];
            copy(what,word);
            while(!colon && next())colon=wcschr(word,L':');
            if(!colon)continue;
            if(wchar_t* c=wcschr(what,L':'))*c=0;
            if(is(what,L"Preamp")) {
                double v;
                if(!next() || !number(word,v)){strange(out,what);return;}
                preamp+=v;
            } else if(is(what,L"Filter")) {
                Band b;
                const Line l=filter(b);
                if(l==Off)continue;
                if(l==Strange){copy(out.why,L"Phase can’t use one of the filters in that text, so nothing changed.");return;}
                if(s.count==MaxBands){copy(out.why,L"That sound has more than 16 dots, so nothing changed.");return;}
                const Band fits=clamp(b);
                moved+=!same(b,fits);
                s.bands[s.count++]=fits;
            } else {
                // These change the sound too, so leaving them out would be wrong.
                static const wchar_t* const others[]={L"GraphicEQ",L"Channel",L"Convolution",L"Delay",L"Copy",L"Include",L"VSTPlugin",L"LoudnessCorrection"};
                for(const wchar_t* o:others)if(is(what,o)){strange(out,o);return;}
            }
        }
        if(!s.count && !preamp){copy(out.why,L"There’s no EQ text on the clipboard. Copy one first, then paste it here.");return;}
        // A negative preamp usually only makes room for the boosts. The limiter does that here.
        const double peak=peakTenths(s)/10.-.3;
        const bool roomOnly=preamp<=0 && (fabs(preamp+fmax(peak,0))<=1 || fabs(preamp-room(s))<.06);
        if(!roomOnly){s.preamp=clamp(round(preamp*10)/10+0.,-24,MostVolume);s.manual=s.preamp!=0;}
        out.ok=s.valid();
        if(!out.ok)copy(out.why,L"Couldn’t read that text.");
        else if(moved)swprintf(out.why,TextMax,moved==1?L"Pasted. %u dot was out of range, so it was moved to the nearest limit.":L"Pasted. %u dots were out of range, so they were moved to the nearest limit.",moved);
        else swprintf(out.why,TextMax,s.count==1?L"Pasted %u dot.":L"Pasted %u dots.",s.count);
    }
private:
    static void strange(Pasted& out,const wchar_t* what){swprintf(out.why,TextMax,L"Phase can’t use the “%ls” part of that text, so nothing changed.",what);}
};
inline Pasted readText(const wchar_t* text){Pasted p;TextReader(text).read(p);return p;}
}
