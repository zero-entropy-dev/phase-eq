#pragma once
#include "library.h"
#include "text.h"
#include "update.h"

// Everything the window does, without the window: which device, which sound, A and B,
// undo, saving, and what Windows has been told. Tests drive it with a pretend PC.
namespace phase {
constexpr unsigned IdMax=128, BytesMax=MaxProfileBytes;

// The bytes the engine reads. The same on every PC and in every language.
inline unsigned encode(const Settings& s,BYTE (&out)[BytesMax]) {
    Profile p={s.count,gain(s),{}};
    memcpy(p.bands,s.bands,sizeof(Band)*s.count);
    return pack(p,out);
}
inline bool decode(const BYTE* in,unsigned size,Settings& s) {
    Profile p;
    s=Settings();
    if(!unpack(p,in,size))return false;
    s.count=p.count;s.preamp=p.trim;
    memcpy(s.bands,p.bands,sizeof(Band)*s.count);
    if(!s.valid())return false;
    // Windows holds only the final volume. One that an older version chose by itself goes back to 0.
    s.manual=s.preamp!=0 && !oldAutomatic(s);
    if(!s.manual)s.preamp=0;
    return s.valid();
}
inline ULONGLONG fingerprint(const void* data,size_t size) {
    ULONGLONG hash=0xcbf29ce484222325;
    for(size_t i=0;i<size;++i)hash=(hash^((const BYTE*)data)[i])*0x100000001b3;
    return hash;
}

enum class Health { Unknown, Idle, Running, Waiting, SwitchedOff, NotUsed, Lost, Blocked };
struct Device { wchar_t id[IdMax],name[TextMax]; bool away,playing; }; // Away: Windows remembers it but it isn't connected.
struct Devices { unsigned count=0; Device list[64]; };

// Every question about the PC, and every change to it. See pc.h and the tests.
struct System {
    virtual ULONGLONG ticks(){return GetTickCount64();}
    virtual bool on(const wchar_t* id)=0;                         // Phase is set up there.
    virtual bool playing(wchar_t (&id)[IdMax])=0;                 // Where Windows plays now.
    virtual void label(const wchar_t* id,wchar_t (&name)[TextMax])=0;
    virtual bool read(const wchar_t* id,BYTE (&data)[BytesMax],unsigned& size)=0; // 0 means none yet.
    virtual bool write(const wchar_t* id,const BYTE* data,unsigned size)=0;
    virtual unsigned report(BYTE* data,unsigned room)=0;          // What the engine says it runs.
    virtual bool alive(DWORD process)=0;
    virtual bool sounding(const wchar_t* id)=0;
    // These can take a while. The window calls them away from its own thread.
    virtual bool list(Devices& found)=0;                         // Connected ones first, then those away.
    virtual void former(const wchar_t* id,Devices& found)=0;      // The same device as Windows knew it before.
    virtual bool play(const wchar_t* id)=0;
    virtual bool refusal(const wchar_t* id,wchar_t (&why)[TextMax])=0; // True when it can't be used.
    virtual bool add(const wchar_t* id,bool allow)=0;             // False when permission was declined.
    virtual int restore()=0;                                      // 0 done, 1 declined, 2 failed.
    virtual bool removable()=0;
    virtual bool accepts()=0;                                     // Windows already loads unsigned effects.
    virtual bool stale()=0;                                       // This app brought another engine or setup script.
    virtual bool newest(Version& v)=0;                            // Asks GitHub. The only time Phase goes online.
    virtual bool visit()=0;                                       // Opens the download page.
};

struct Preset { const wchar_t* name; unsigned group,count; Band bands[10]; };
// Gentle on purpose, and as loud as Flat to within half a dB on music, or the louder one would
// always seem better. check.cpp measures both, and that no two sound alike.
static const Preset presets[]={
    {L"Flat",0,10,{{31.5,0,1},{63,0,1},{125,0,1},{250,0,1},{500,0,1},{1000,0,1},{2000,0,1},{4000,0,1},{8000,0,1},{16000,0,1}}},
    // For a taste.
    {L"Warm",1,3,{{190,1.6,.6},{1500,-1.2,.6},{6500,-1.8,.6}}},
    {L"Clarity",1,3,{{260,-2.2,.8},{3000,1.3,.8},{10500,1.8,.7}}},
    {L"Bass lift",1,2,{{105,3,.7,Low},{800,-1.1,.4}}},
    {L"Less boom",1,3,{{40,1,.9},{125,-3.3,1},{900,1,.4}}},
    {L"Softer treble",1,3,{{700,1,.4},{3500,-1.3,.9},{7500,-3,.7,High}}},
    {L"Sparkle",1,2,{{2600,-1.7,.7},{9000,3.3,.7,High}}},
    // For music.
    {L"Acoustic",2,6,{{60,-1.5,.8},{190,2,.8},{550,-2,.9},{1900,1.2,.8},{4500,-1.2,1},{11000,3,.7,High}}},
    {L"Electronic",2,4,{{50,3,.9},{320,-2.5,.8},{1500,.3,.7},{11000,2.3,.7}}},
    {L"Rock",2,3,{{90,2.5,.9},{480,-2.7,.7},{2700,2,.9}}},
    // For a situation.
    {L"Quiet listening",3,3,{{120,3,.7,Low},{1000,-2.3,.45},{8000,2.6,.7,High}}},          // Ears lose both ends when it's quiet.
    {L"Late night",3,3,{{90,-3.5,.7,Low},{900,1.5,.5},{9000,-1.5,.7,High}}},               // Deep bass goes through walls.
    {L"Podcasts",3,4,{{140,-3,.7,Low},{350,-.7,.9},{2300,2.6,.7},{8500,-2,.7,High}}},      // Less rumble and hiss, clearer words.
    {L"Films",3,4,{{45,3,.8},{220,-2,.8},{2300,2,.8},{8000,-1.5,.8}}},
    {L"Games",3,4,{{70,-2.5,.7,Low},{230,1.5,.9},{800,-2.5,.7},{3900,2.3,.9}}},            // Footsteps over explosions.
    {L"Small speakers",3,4,{{55,-2,.7,Low},{180,2.6,.8},{950,-2.2,.6},{8000,1,.7,High}}}}; // Bass where they can still play it.
constexpr unsigned PresetCount=sizeof presets/sizeof *presets;
// The three before 0.8. Someone still using one keeps its sound, with a name that says why it
// isn't the one in the list.
static const Preset oldPresets[]={
    {L"Warm (old)",0,3,{{95,3.5,.68},{380,-1.5,1},{3400,-1,.75}}},
    {L"Clarity (old)",0,3,{{260,-2,.8},{2300,2,.85},{8500,2.5,.8}}},
    {L"Electronic (old)",0,4,{{60,4,.75},{320,-2,1},{3200,1,.9},{10500,3,.6}}}};

struct History {
    static constexpr unsigned Most=50;
    Settings list[Most];
    unsigned count=0;
    void push(const Settings& s) {
        if(count==Most){memmove(list,list+1,sizeof(Settings)*(Most-1));--count;}
        list[count++]=s;
    }
};

class Editor {
public:
    System* pc=nullptr;
    Library library;
    Curve curve;
    wchar_t id[IdMax]={},device[TextMax]={},elsewhere[TextMax]={};
    wchar_t name[NameMax]={},notice[TextMax]={};
    bool linked=false;    // Edits reach this device.
    bool enabled=false;   // The device has a sound other than flat.
    bool rejected=false;  // A change didn't get through. Keeps trying.
    bool bypassed=false,isB=false,hasOther=false,kept=false;
    bool stuck=false;     // The device holds a sound this version can't read.
    bool pending=false;   // An edit is waiting to be written.
    bool canUndoNotice=false;
    bool returned=false;  // Windows took this device for a new one, and its old sound is back.
    Health health=Health::Unknown;

    bool begin(System& system,const wchar_t* folder=nullptr) {
        pc=&system;
        const bool ok=library.open(folder);
        open(nullptr);
        return ok;
    }
    // The window calls this after anything that may have moved the curve.
    // Steps that follow each other quickly, like scrolling, undo as one.
    bool edited(bool step=false) {
        const Settings now=curve.settings();
        if(now.is(previous))return false;
        const bool joined=(step && stepping && pc->ticks()-steppedAt<700) || (inDrag && (curve.dragging || curve.sliding || ending));
        if(!joined){undos->push(previous);redos->count=0;}
        flatAt=0;stepping=step;steppedAt=pc->ticks();
        inDrag=curve.dragging || curve.sliding; // One slide of the volume is one undo, like a drag.
        previous=now;
        notice[0]=0;canUndoNotice=false;
        if(!now.is(shown))pending=true;
        return true;
    }
    void stepsEnded(){stepping=false;} // Another dot was picked, so its steps undo on their own.
    void dragEnded(){ending=true;edited();ending=inDrag=false;}
    void dragCancelled() {
        // The step this drag recorded goes away with it.
        if(inDrag && undos->count){previous=undos->list[--undos->count];}
        inDrag=false;
        if(!curve.settings().is(shown))pending=true;
    }
    // Send the latest curve to the device. Called a moment after an edit, and on close.
    void apply() {
        pending=false;
        const Settings now=curve.settings();
        if(shown.is(now))return;
        shown=now;unsaved=true;
        if(linked && !bypassed)write(now.shaped()?&now:nullptr);
    }
    double volume() const {return gain(curve.settings());}

    bool undo(bool forward) {
        History &from=forward?*redos:*undos,&to=forward?*undos:*redos;
        if(!from.count || curve.dragging || curve.pulling)return false;
        // Undoing Flat brings back the saved sound's name with its curve.
        if(flatAt && undos->count+(forward?1:0)==flatAt) {
            kept=!forward;copy(name,forward?L"":flattened.name);
            if(!forward)saved=flattened.saved;
            unsaved=true;
        }
        to.push(previous);
        const Settings back=from.list[--from.count];
        const int was=curve.selected;
        const bool onlyVolume=back.sameBands(curve.settings());
        curve.load(back);
        if(onlyVolume)curve.selected=was;
        else if(was>=0 && was<int(curve.count))curve.selected=was;
        previous=curve.settings();stepping=false;
        notice[0]=0;canUndoNotice=false;pending=true;
        return true;
    }
    bool canUndo(bool forward) const {return (forward?redos:undos)->count>0;}
    void removeDot(int i) {
        if(i<0 || i>=int(curve.count))return;
        wchar_t pitch[24];
        hertz(curve.bands[i].hz,pitch);
        if(!curve.remove(i))return;
        edited();
        swprintf(notice,TextMax,L"Removed the %ls dot.",pitch);canUndoNotice=true;
    }
    void removeFlat() {
        const unsigned n=curve.removeFlat();
        if(!n)return;
        edited();
        swprintf(notice,TextMax,n==1?L"Removed %u flat dot.":L"Removed %u flat dots.",n);canUndoNotice=true;
    }
    static void hertz(double hz,wchar_t (&out)[24]) {
        const int n=int(hz+.5);
        if(n>=1000)swprintf(out,24,L"%d,%03d Hz",n/1000,n%1000);
        else if(fabs(hz-n)<.05)swprintf(out,24,L"%d Hz",n);
        else swprintf(out,24,L"%.1f Hz",hz);
    }

    void toggle() {
        if(!linked || curve.dragging)return;
        pending=false;
        shown=curve.settings();unsaved=true;
        const bool off=enabled;
        if(write(off || !shown.shaped()?nullptr:&shown)==Wrote::Yes)bypassed=off;
    }
    bool canToggle() const {return linked && (enabled || bypassed || curve.settings().shaped());}

    // The first B is a copy of A without its saved name, so saving B can't replace A.
    void compare(bool b) {
        if(b==isB || curve.dragging || curve.pulling)return;
        Side from=here(),to=hasOther?other:Side();
        if(!hasOther){to.current=from.current;to.selected=from.selected;}
        pending=false;unsaved=true;
        if(linked && !bypassed) {
            const Wrote w=write(to.current.shaped()?&to.current:nullptr);
            if(w==Wrote::Conflict)return;
            if(w==Wrote::No){shown=from.current;return;}
        }
        other=from;hasOther=true;isB=b;
        take(to);
        shown=previous=curve.settings();
        History* t=undos;undos=otherUndos;otherUndos=t;
        t=redos;redos=otherRedos;otherRedos=t;
        flatAt=0;stepping=false;notice[0]=0;canUndoNotice=false;
    }

    const wchar_t* preset() const {
        const Settings now=curve.settings();
        const auto is=[&](const Preset& p){
            bool same=p.count==now.count;
            for(unsigned i=0;same && i<p.count;++i)same=phase::same(p.bands[i],now.bands[i]);
            return same;
        };
        if(kept || now.manual)return nullptr;
        for(const Preset& p:presets)if(is(p))return p.name;
        for(const Preset& p:oldPresets)if(is(p))return p.name;
        return nullptr;
    }
    const wchar_t* title() const {
        if(kept)return name;
        const wchar_t* p=preset();
        return p?p:L"Custom";
    }
    bool clean() const {return kept?curve.settings().is(saved):preset()!=nullptr;}
    void choosePreset(unsigned i) {
        Settings s;
        s.count=presets[i].count;memcpy(s.bands,presets[i].bands,sizeof(Band)*s.count);
        name[0]=0;kept=false;
        use(s);
    }
    // Windows remembers every device it ever saw. Of those away, keep the ones with a sound of
    // their own, and leave out an older copy of one already listed.
    void sift(Devices& d) const {
        unsigned n=0;
        for(unsigned i=0;i<d.count;++i) {
            bool keep=true;
            if(d.list[i].away) {
                Draft was;
                keep=library.restore(d.list[i].id,was)==Kept::Ok && worth(was);
                for(unsigned k=0;keep && k<n;++k)keep=wcscmp(d.list[k].name,d.list[i].name)!=0;
            }
            if(keep){if(n!=i)d.list[n]=d.list[i];++n;}
        }
        d.count=n;
    }
    // One click back to nothing, for the version that is playing.
    bool canFlatten() const {return kept?curve.settings().shaped():preset()!=presets[0].name;}
    void flatten() {
        if(!canFlatten() || curve.dragging || curve.pulling)return;
        const Side was=here();
        choosePreset(0);
        flattened=was;flatAt=was.kept?undos->count:0;
        copy(notice,L"Set to flat.");canUndoNotice=true;
    }
    void chooseSaved(const Entry& e) {
        copy(name,e.name);kept=true;saved=e.sound;
        use(e.sound);
        swprintf(notice,TextMax,L"Loaded “%ls”.",name);
    }
    // Saves over the sound that was loaded. False asks the window for a name.
    bool save() {
        if(!kept)return false;
        const Settings now=curve.settings();
        flatAt=0;
        switch(library.save(name,now,&saved)) {
            case Library::Saved::Ok:saved=now;unsaved=true;say(L"Saved.");break;
            case Library::Saved::Changed:say(L"This sound was changed in another window. Save it under a new name.");break;
            default:say(L"Couldn’t save. Try again.");
        }
        return true;
    }
    bool saveAs(const wchar_t* as,bool replace) {
        Shelf shelf;
        const Settings now=curve.settings();
        const Entry* old=library.read(shelf)==Kept::Ok?shelf.find(as):nullptr;
        if(old && !replace)return false;
        const auto done=library.save(old?old->name:as,now,old?&old->sound:nullptr);
        if(done!=Library::Saved::Ok){say(L"Couldn’t save. Try again.");return true;}
        copy(name,old?old->name:as);kept=true;saved=now;unsaved=true;flatAt=0;
        swprintf(notice,TextMax,L"Saved “%ls”.",name);canUndoNotice=false;
        return true;
    }
    void forget(const wchar_t* which) {
        const bool mine=kept && CompareStringOrdinal(which,-1,name,-1,TRUE)==CSTR_EQUAL;
        wchar_t gone[NameMax];
        copy(gone,which);
        if(library.forget(gone)!=Library::Saved::Ok){say(L"Couldn’t delete that sound.");return;}
        flatAt=0;
        if(mine){name[0]=0;kept=false;unsaved=true;}
        swprintf(notice,TextMax,L"Deleted “%ls”.",gone);canUndoNotice=false;
    }
    // False when another sound already has that name.
    bool rename(const wchar_t* which,const wchar_t* as) {
        wchar_t was[NameMax];
        copy(was,which);
        const auto done=library.rename(was,as);
        if(done==Library::Saved::Taken)return false;
        if(done!=Library::Saved::Ok){say(L"Couldn’t rename that sound.");return true;}
        const auto mine=[&](const wchar_t* n){return CompareStringOrdinal(was,-1,n,-1,TRUE)==CSTR_EQUAL;};
        flatAt=0;
        if(kept && mine(name)){copy(name,as);unsaved=true;}
        if(hasOther && other.kept && mine(other.name)){copy(other.name,as);unsaved=true;}
        swprintf(notice,TextMax,L"Renamed to “%ls”.",as);canUndoNotice=false;
        return true;
    }
    // A sound from the clipboard. It has no name until someone saves it.
    void paste(const Pasted& p) {
        if(!p.ok){say(p.why);return;}
        name[0]=0;kept=false;
        use(p.sound);
        copy(notice,p.why);canUndoNotice=true;
    }
    void say(const wchar_t* text){copy(notice,text);canUndoNotice=false;}

    // Remember the curve, the name and B for this device.
    void saveDraft() {
        if(pending)apply();
        // A change the device never took would hide what is really playing next time.
        if(!unsaved || rejected)return;
        Draft d;
        d.now=here();d.hasOther=hasOther;d.other=other;d.isB=isB;d.bypassed=bypassed;
        if(library.remember(linked?id:nullptr,d))unsaved=false;
        else say(L"Couldn’t save your place for next time.");
    }
    // Show the sound that belongs to this device. Each one keeps its own.
    bool show(const wchar_t* want) {
        if(linked && !wcscmp(want,id))return true;
        BYTE data[BytesMax];
        unsigned size;
        Settings live;
        if(!pc->on(want) || !pc->read(want,data,size) || (size && !decode(data,size,live)))return false;
        wchar_t next[IdMax];
        copy(next,want);
        saveDraft();
        open(next);
        // A fresh setup is flat. Put back the sound this device had before.
        if(linked && !enabled && !bypassed && curve.settings().shaped()) {
            unsaved=true;
            const Settings now=curve.settings();
            write(&now);
        }
        return linked;
    }
    // After a pick, the window stays on that device until Windows catches up.
    void picked(const wchar_t* want,bool moved) {
        copy(waitingFor,moved?L"":want);
    }
    // Look for news twice a second. True when the window should redraw.
    bool tick(bool quiet) {
        bool changed=false;
        wchar_t now[IdMax]=L"";
        const bool known=pc->playing(now);
        if(linked) {
            changed=poll(known?now:L"");
            if(health==Health::Lost){linked=enabled=pending=false;rejected=false;changed=true;}
        } else if(rejected && id[0] && pc->on(id)) {
            BYTE data[BytesMax];
            unsigned size;
            if(pc->read(id,data,size)) {
                changed=true;
                if(same(data,size,expected,expectedSize)) {
                    // Back, and untouched meanwhile. Finish the change that failed.
                    linked=true;rejected=false;pending=false;
                    shown=curve.settings();unsaved=true;
                    if(write(bypassed || !shown.shaped()?nullptr:&shown)==Wrote::Yes)say(L"Reconnected.");
                } else open(wcscpy(scratch,id));
            }
        }
        if(!quiet || pending || !known)return changed;
        if(!wcscmp(now,waitingFor))waitingFor[0]=0;
        if(waitingFor[0] || !wcscmp(now,id)) {
            // Set up from somewhere else while this window was open.
            BYTE data[BytesMax];
            unsigned size;
            if(linked || rejected || stuck || !id[0] || !pc->on(id) || !pc->read(id,data,size))return changed;
            saveDraft();
            open(wcscpy(scratch,id));
            return true;
        }
        if(pc->on(now))return show(now) || changed;
        // A new device. Go there too, so that its Set up button is in sight.
        if(!rejected){saveDraft();open(nullptr);return true;}
        return changed;
    }
    // Another window may have changed this device while this one was in the background.
    bool refresh() {
        BYTE data[BytesMax];
        unsigned size;
        if(!linked || pending || curve.dragging || !pc->read(id,data,size) || same(data,size,expected,expectedSize))return false;
        saveDraft();
        open(wcscpy(scratch,id));
        return true;
    }
    void open(const wchar_t* want) {
        wchar_t target[IdMax]=L"";
        if(want && pc->on(want))copy(target,want);
        else if(!pc->playing(target))target[0]=0;
        copy(id,target);
        device[0]=elsewhere[0]=notice[0]=0;
        linked=enabled=rejected=pending=unsaved=canUndoNotice=stuck=returned=false;
        health=Health::Unknown;suspect=0;written=0;expectedSize=0;flatAt=0;
        if(id[0])pc->label(id,device);
        const bool ready=id[0] && pc->on(id);
        Draft d;
        const Kept found=library.restore(ready?id:nullptr,d);
        bool hasDraft=found==Kept::Ok,outdated=false;
        Settings live;
        if(ready && pc->read(id,expected,expectedSize)) {
            BYTE mine[BytesMax];
            enabled=expectedSize && !flat(expected,expectedSize);
            // The draft remembers a chosen volume that happens to equal an older automatic one.
            if(enabled && hasDraft && same(mine,encode(d.now.current,mine),expected,expectedSize))live=d.now.current;
            else if(enabled)stuck=!decode(expected,expectedSize,live);
            if(stuck)enabled=false;
            else {
                outdated=enabled && !same(mine,encode(live,mine),expected,expectedSize);
                linked=true;
            }
        }
        const bool back=linked && !enabled && found==Kept::Missing && inherit(d);
        hasDraft|=back;
        // What is playing wins over a draft that disagrees with it.
        if(hasDraft && enabled && !live.is(d.now.current))hasDraft=false;
        name[0]=0;kept=hasOther=isB=bypassed=false;
        undos->count=redos->count=otherUndos->count=otherRedos->count=0;
        Side first;
        if(hasDraft) {
            first=d.now;
            hasOther=d.hasOther;other=d.other;isB=d.isB && hasOther;
            bypassed=d.bypassed && linked && !enabled;
            // A name belongs to the draft only while the saved sound is still the same one.
            Shelf shelf;
            const Entry* e=first.kept && first.name[0] && library.read(shelf)==Kept::Ok?shelf.find(first.name):nullptr;
            first.kept=e && e->sound.is(first.saved);
        } else {
            if(enabled)first.current=live;
            else {first.current.count=10;memcpy(first.current.bands,presets[0].bands,sizeof presets[0].bands);}
            first.selected=first.current.count==10?5:int(first.current.count)-1;
        }
        if(found==Kept::Bad && !notice[0])say(L"Couldn’t read where you left off. Your saved sounds are untouched.");
        take(first);
        shown=previous=curve.settings();
        stepping=inDrag=ending=false;
        if(linked){wchar_t now[IdMax]=L"";poll(pc->playing(now)?now:L"");}
        // Bring a sound from an older version to the volume shown here.
        if(outdated && linked){const Settings now=curve.settings();write(&now);}
        if(back) {
            const Settings now=curve.settings();
            unsaved=true;
            if(!bypassed && now.shaped())returned=write(&now)==Wrote::Yes;
            saveDraft(); // From here on it is this device's own.
            if(returned)swprintf(notice,TextMax,L"%ls is back, with the sound it had before.",device);
        }
    }
    // The line at the bottom of the window.
    void status(wchar_t (&out)[TextMax]) const {
        const wchar_t* side=isB?L"B":L"A";
        if(notice[0]){copy(out,notice);return;}
        if(rejected){swprintf(out,TextMax,L"Lost touch with %ls. Phase keeps trying to reconnect.",device);return;}
        if(stuck){swprintf(out,TextMax,L"Phase doesn’t recognise the sound on %ls, so it left it alone.",device);return;}
        if(!id[0]){copy(out,L"No speakers or headphones are connected. You can still try things out.");return;}
        if(!linked){swprintf(out,TextMax,L"Phase isn’t set up on %ls yet, so this doesn’t change your sound.",device);return;}
        if(blocked()){copy(out,L"A Windows setting that Phase needs is off. Click Fix.");return;}
        if(elsewhere[0]){swprintf(out,TextMax,L"You’re changing %ls, but Windows is playing through %ls.",device,elsewhere);return;}
        if(!enabled){copy(out,bypassed || curve.settings().shaped()?L"EQ is off. You’re hearing the original sound.":L"Drag a dot, or pull the line to add one.");return;}
        switch(health) {
            case Health::Running:swprintf(out,TextMax,L"Version %ls is working. It stays on after you close this window.",side);break;
            case Health::Idle:swprintf(out,TextMax,L"Version %ls is ready. It starts when something plays.",side);break;
            case Health::Waiting:swprintf(out,TextMax,L"Version %ls is saved, but Windows is still playing an older one.",side);break;
            case Health::SwitchedOff:swprintf(out,TextMax,L"Version %ls is saved, but audio enhancements are off for %ls in Windows.",side,device);break;
            case Health::NotUsed:swprintf(out,TextMax,L"Version %ls is saved, but %ls is playing without Phase.",side,device);break;
            default:swprintf(out,TextMax,L"Version %ls is saved, but Phase can’t tell if Windows is using it.",side);
        }
    }
    // Nothing in the status line needs reading: the EQ is working, waiting for sound, or off by choice.
    // The light by the device name says it instead.
    bool routine() const {
        return !notice[0] && !rejected && !stuck && id[0] && linked && !blocked() && !elsewhere[0] &&
            (!enabled || health==Health::Running || health==Health::Idle);
    }
    // Windows will refuse the engine the next time its audio starts. Removing another EQ can do this.
    bool blocked() const {return linked && health==Health::Blocked;}
    // True when something needs the person's attention, not just a progress note.
    bool worried() const {
        return rejected || (linked && (blocked() || elsewhere[0] || (enabled && (health==Health::Waiting || health==Health::SwitchedOff || health==Health::NotUsed))));
    }
private:
    enum class Wrote { Yes, No, Conflict };
    BYTE expected[BytesMax]={};
    unsigned expectedSize=0,suspect=0;
    ULONGLONG written=0,steppedAt=0;
    Settings shown,previous,saved;
    Side other,flattened;  // What the Flat button replaced, and
    unsigned flatAt=0;     // how many undo steps there were just after. 0 is none.
    History histories[4];
    History *undos=histories,*redos=histories+1,*otherUndos=histories+2,*otherRedos=histories+3;
    bool unsaved=false,stepping=false,inDrag=false,ending=false;
    wchar_t waitingFor[IdMax]={},scratch[IdMax]={};

    // Pairing again or another USB port can make Windows give a device a new ID. Find the sound
    // it had under the old one, the latest if there are several.
    bool inherit(Draft& d) const {
        static Devices before;
        pc->former(id,before);
        ULONGLONG newest=0;
        for(unsigned i=0;i<before.count;++i) {
            Draft was;
            const ULONGLONG at=library.when(before.list[i].id);
            if(at<=newest || library.restore(before.list[i].id,was)!=Kept::Ok || !worth(was))continue;
            newest=at;d=was;
        }
        return newest!=0;
    }
    static bool worth(const Draft& d){return d.now.current.shaped() || (d.hasOther && d.other.current.shaped());}
    static bool flat(const BYTE* data,unsigned size) {
        static const BYTE none[16]={'P','E','Q','1'};
        return !size || (size==16 && !memcmp(data,none,16));
    }
    // A device with no sound yet plays flat, so the two count as the same.
    static bool same(const BYTE* a,unsigned n,const BYTE* b,unsigned m) {
        return (n==m && !memcmp(a,b,n)) || (flat(a,n) && flat(b,m));
    }
    Side here() const {
        Side s;
        s.current=curve.settings();copy(s.name,name);s.kept=kept;s.saved=saved;s.selected=curve.selected;
        return s;
    }
    void take(const Side& s) {
        curve.load(s.current);
        if(s.selected>=0 && s.selected<int(curve.count))curve.selected=s.selected;
        kept=s.kept;saved=s.saved;copy(name,s.kept?s.name:L"");
    }
    void use(const Settings& s) {
        curve.load(s);
        edited();
        notice[0]=0;canUndoNotice=false;
        pending=false;shown=s;unsaved=true;
        // Choosing a sound means wanting to hear it, unless EQ was turned off on purpose.
        if(linked && !bypassed)write(s.shaped()?&s:nullptr);
    }
    Wrote write(const Settings* s) {
        BYTE next[BytesMax],now[BytesMax];
        const Settings none;
        const Settings want=s?*s:none;
        const bool active=want.shaped();
        const unsigned size=encode(active?want:none,next);
        unsigned got=0;
        if(pc->on(id) && pc->read(id,now,got)) {
            if(!same(now,got,expected,expectedSize)) {
                // Another window got there first. Show its sound, and keep this one in Undo.
                const Settings mine=curve.settings();
                open(wcscpy(scratch,id));
                undos->push(mine);
                say(L"Another window changed this device. Undo brings your version back.");canUndoNotice=true;
                return Wrote::Conflict;
            }
            // A writer can see its own cached value, so the device is opened again to check.
            if(pc->write(id,next,size) && pc->read(id,now,got) && same(now,got,next,size)) {
                memcpy(expected,next,size);expectedSize=size;
                enabled=active;written=pc->ticks();
                return Wrote::Yes;
            }
        }
        linked=enabled=false;rejected=true;pending=false;notice[0]=0;canUndoNotice=false;
        return Wrote::No;
    }
    // A saved sound alone never counts as working. Ask the engine what it is running.
    bool poll(const wchar_t* now) {
        const Health was=health;
        wchar_t where[TextMax];
        copy(where,elsewhere);
        elsewhere[0]=0;
        if(now[0] && wcscmp(now,id))pc->label(now,elsewhere);
        Health seen=look();
        // Windows delivers an edit a moment later. Other doubts must last two looks.
        if(seen==Health::Waiting && pc->ticks()-written<1000)seen=was;
        if((seen==Health::Waiting || seen==Health::NotUsed) && was!=seen && ++suspect<2)seen=was;
        else suspect=0;
        health=seen;
        return was!=health || wcscmp(where,elsewhere);
    }
    Health look() {
        if(!pc->on(id))return Health::Lost;
        if(!pc->accepts())return Health::Blocked;
        BYTE data[16+24*64];
        const unsigned size=pc->report(data,sizeof data);
        unsigned count=0,off=0,others=0,match=0;
        if(size==~0u)return Health::Unknown;
        if(size) {
            DWORD process;
            if(size<16 || memcmp(data,"PNOW",4))return Health::Unknown;
            memcpy(&process,data+4,4);memcpy(&count,data+12,4);
            if(count>64 || size<16+24*count)return Health::Unknown;
            if(!pc->alive(process))count=0;
        }
        static const BYTE none[16]={'P','E','Q','1'};
        const ULONGLONG mine=fingerprint(id,wcslen(id)*sizeof(wchar_t));
        const ULONGLONG sound=expectedSize?fingerprint(expected,expectedSize):fingerprint(none,16);
        for(unsigned i=0;i<count;++i) {
            DWORD state;
            ULONGLONG playing,output;
            memcpy(&state,data+16+24*i,4);memcpy(&playing,data+24+24*i,8);memcpy(&output,data+32+24*i,8);
            if(output!=mine)continue;
            if(state==1){if(playing==sound)++match;else ++others;}
            else if(state==2)++off; // Raw streams (3) ask Windows for no effects at all.
        }
        if(others)return Health::Waiting;
        if(match)return Health::Running;
        if(off)return Health::SwitchedOff;
        // Sound without the engine means Windows is not using Phase.
        return pc->sounding(id)?Health::NotUsed:Health::Idle;
    }
};
}
