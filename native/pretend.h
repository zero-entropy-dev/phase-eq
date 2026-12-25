#pragma once
#include "editor.h"

// A pretend PC for the tests. It has three devices and no sound, and touches nothing real.
namespace phase {
// Where a preset is in the list, whatever order that has.
static unsigned named(const wchar_t* name){for(unsigned i=0;i<PresetCount;++i)if(!wcscmp(presets[i].name,name))return i;abort();}
static const unsigned Warm=named(L"Warm"),Clarity=named(L"Clarity"),Electronic=named(L"Electronic");
#define PHASE_FAKE(n) L"{0.0.0.00000000}.{0000000" n L"-0000-0000-0000-000000000000}"
struct Pretend final: System {
    struct One {
        wchar_t id[IdMax],name[TextMax];
        bool ready,connected;
        BYTE sound[BytesMax];
        unsigned size;
        DWORD state;     // What the engine reports: 1 working, 2 off in Windows.
        ULONGLONG lag;   // The sound the engine is still on, when it is behind.
    } devices[3];
    int now=0;
    ULONGLONG clock=1000;
    bool music=true,engineAlive=true,failWrites=false,playFails=false,declined=false,addFails=false,refuse=false,removes=true,accepting=true,old=false;
    int writes=0,plays=0,adds=0,asked=0;
    void (*during)(Pretend&)=nullptr; // Runs inside setup, to check the window meanwhile.

    Pretend() {
        static const wchar_t* const ids[]={PHASE_FAKE("A"),PHASE_FAKE("B"),PHASE_FAKE("C")};
        static const wchar_t* const names[]={L"Headphones (WH-1000XM3)",L"Speakers",L"Dock & Monitor"};
        memset(devices,0,sizeof devices);
        for(int i=0;i<3;++i) {
            copy(devices[i].id,ids[i]);copy(devices[i].name,names[i]);
            devices[i].ready=i<2;devices[i].connected=true;devices[i].state=1;
        }
    }
    One* find(const wchar_t* id) {
        for(One& d:devices)if(id && !wcscmp(d.id,id))return &d;
        return nullptr;
    }
    ULONGLONG ticks() override {return clock;}
    bool on(const wchar_t* id) override {One* d=find(id);return d && d->ready;}
    bool playing(wchar_t (&id)[IdMax]) override {id[0]=0;if(now<0)return false;copy(id,devices[now].id);return true;}
    void label(const wchar_t* id,wchar_t (&name)[TextMax]) override {One* d=find(id);copy(name,d?d->name:L"this device");}
    bool read(const wchar_t* id,BYTE (&data)[BytesMax],unsigned& size) override {
        One* d=find(id);
        if(!d || !d->ready || !d->connected)return false;
        size=d->size;memcpy(data,d->sound,size);
        return true;
    }
    bool write(const wchar_t* id,const BYTE* data,unsigned size) override {
        One* d=find(id);
        if(!d || !d->ready || !d->connected || failWrites)return false;
        memcpy(d->sound,data,size);d->size=size;++writes;
        return true;
    }
    unsigned report(BYTE* data,unsigned room) override {
        const DWORD process=1,changes=1,count=1;
        if(room<40)return ~0u;
        if(now<0 || !music || !devices[now].ready || !devices[now].state)return 0;
        const One& d=devices[now];
        static const BYTE none[16]={'P','E','Q','1'};
        const ULONGLONG sound=d.lag?d.lag:d.size?fingerprint(d.sound,d.size):fingerprint(none,16),output=fingerprint(d.id,wcslen(d.id)*sizeof(wchar_t));
        memcpy(data,"PNOW",4);memcpy(data+4,&process,4);memcpy(data+8,&changes,4);memcpy(data+12,&count,4);
        memcpy(data+16,&d.state,4);memset(data+20,0,4);memcpy(data+24,&sound,8);memcpy(data+32,&output,8);
        return 40;
    }
    bool alive(DWORD) override {return engineAlive;}
    bool sounding(const wchar_t* id) override {return music && now>=0 && find(id)==&devices[now];}
    bool list(Devices& found) override {
        found.count=0;
        for(int away=0;away<2;++away)for(const One& d:devices)if(d.connected==!away && (d.connected || d.ready)) {
            Device& to=found.list[found.count++];
            copy(to.id,d.id);copy(to.name,d.name);to.away=away!=0;to.playing=!away && now>=0 && &d==&devices[now];
        }
        return true;
    }
    void former(const wchar_t* id,Devices& found) override {
        found.count=0;
        for(const One& d:devices)if(!d.connected && wcscmp(d.id,id) && !wcscmp(d.name,find(id)->name)) {
            Device& to=found.list[found.count++];
            copy(to.id,d.id);copy(to.name,d.name);to.away=true;
        }
    }
    bool play(const wchar_t* id) override {
        ++plays;
        if(playFails || !find(id))return false;
        now=int(find(id)-devices);
        return true;
    }
    bool refusal(const wchar_t*,wchar_t (&why)[TextMax]) override {
        if(refuse)copy(why,L"Audio enhancements are off for this device.");
        return refuse;
    }
    bool add(const wchar_t* id,bool allow) override {
        ++adds;
        if(during)during(*this);
        if(declined)return false;
        if(addFails || !(accepting || allow))return true;
        accepting=true;old=false;find(id)->ready=true;
        return true;
    }
    bool accepts() override {return accepting;}
    bool stale() override {return old;}
    bool online=true;
    Version released;
    int looks=0,visits=0;
    bool newest(Version& v) override {++looks;v=released;return online;}
    bool visit() override {++visits;return true;}
    int restore() override {
        if(declined)return 1;
        for(One& d:devices){d.ready=false;d.size=0;}
        return 0;
    }
    bool removable() override {return removes;}
};
}
