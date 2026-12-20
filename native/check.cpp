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

    check(c.press(h,false,false,false),"grab");
    check(!c.drag({h.x,h.y-2},false) && c.bands[0].db==0,"a shaky click changes nothing");
    check(c.drag({h.x+90,h.y-60},false) && near(c.bands[0].db,6,1e-9) && c.bands[0].hz==1000,"up is louder, and sideways is ignored");
    check(near(c.handle(0).y,h.y-60,1e-9),"the dot stays under the pointer");
    c.drag({h.x,h.y-5000},false);
    check(c.bands[0].db==12,"loudness stops at the top");
    c.drag({h.x,h.y+5000},false);
    check(c.bands[0].db==-12,"loudness stops at the bottom");
    c.drag({h.x,h.y},false);
    check(near(c.bands[0].db,0,1e-12),"returning to the start undoes the drag");
    c.release();
    check(!c.dragging && !c.drag({h.x,h.y-60},false),"nothing moves after release");

    // Shift slows the drag from where it is, without a jump.
    c=one();c.press(h,false,false,false);
    c.drag({h.x,h.y-60},false);
    c.drag({h.x,h.y-60},true);
    check(near(c.bands[0].db,6,1e-9),"pressing Shift must not jump");
    c.drag({h.x,h.y-80},true);
    check(near(c.bands[0].db,6.3,1e-9),"Shift moves at 15% speed");
    c.release();

    c=one(3);
    check(c.press(c.handle(0),false,false,true),"grab for pitch");
    c.drag({h.x+200,h.y-50},false);
    check(near(c.bands[0].hz,10000,1e-6) && c.bands[0].db==3,"Alt changes pitch only");
    c.drag({h.x+1e9,0},false);check(c.bands[0].hz==20000,"pitch stops at 20 kHz");
    c.drag({h.x-1e9,0},false);check(c.bands[0].hz==20,"pitch stops at 20 Hz");
    c.release();

    c=one(5);
    check(!c.press(c.handle(0),true,false,false) && c.bands[0].db==0 && !c.dragging,"a double-click resets the loudness");
    check(!c.press({60,30},false,false,false) && c.selected==0,"a press on empty graph does not drag");
    check(c.wheel({60,30},1) && near(c.bands[0].q,1.15,1e-12),"the wheel sharpens");
    for(int i=0;i<100;++i)c.wheel({60,30},1);
    check(c.bands[0].q==10,"sharpness has a limit");
    check(c.nudge(0,1,false) && c.bands[0].db==.5 && c.nudge(0,-1,true) && near(c.bands[0].db,.4,1e-12),"arrow keys change loudness");
    check(c.nudge(1,0,false) && near(c.bands[0].hz,1000*pow(2,.5/6),1e-9),"arrow keys change pitch");
    check(c.press(c.handle(0),false,false,false) && !c.nudge(0,1,false) && !c.wheel({60,30},1),"keys and wheel wait for a drag");

    const Band two[]={{1000,12,1},{1100,0,1}},bad={1000,13,1};
    check(c.load(two,2) && c.range==12 && c.selected==1,"two bands");
    c.area={50,20,600,240};
    const double top=c.handle(1).y;
    check(c.press(c.handle(1),false,false,false),"grab the second dot");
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
    check(c.press({200,line},false,false,false) && c.pulling && c.count==1,"a press on the line waits");
    check(!c.drag({200,line-4},false) && c.count==1,"a small wobble adds nothing");
    c.release();
    check(c.count==1 && !c.pulling,"a click on the line adds nothing");
    c.press({200,line},false,false,false);
    check(c.drag({230,line-60},false) && c.count==2 && c.selected==0 && near(c.bands[0].db,6,1e-9) && near(c.x(c.bands[0].hz),200,.1),
        "pulling adds a dot under the pointer and shapes it at once");
    c.drag({230,line-30},false);
    check(near(c.bands[0].db,3,1e-9),"the same pull keeps shaping");
    c.cancel();
    check(c.count==1 && c.bands[0].hz==1000 && !c.dragging,"Escape takes the new dot away again");
    check(!c.press({200,line},true,false,false) && c.count==1,"a double-click on the line adds nothing");

    check(c.press(c.handle(0),false,false,false) && c.drag({0,0},false) && c.bands[0].db==12,"a drag to undo");
    c.cancel();
    check(c.bands[0].db==0,"Escape puts a dragged dot back");
    check(c.add() && c.bands[0].hz==141.4 && c.selected==0 && c.bands[0].db==0,"a new dot goes in the widest gap, flat");
    check(c.remove(0) && c.count==1 && c.bands[0].hz==1000 && c.selected==0,"remove");
    check(c.remove(0) && !c.count && c.selected==-1 && !c.remove(0),"remove the last one");
    c.area={50,20,600,240};
    check(c.press({200,c.y(0)},false,false,false) && c.drag({200,c.y(0)-40},false) && c.count==1,"the line works with no dots at all");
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
    check(c.volume(-3) && c.manual && !c.volume(-3) && !c.volume(7) && c.volume(-.04) && !c.manual && !signbit(c.preamp),"0 means no volume was chosen");
    puts("PASS overall volume and the engine's format");
}

static wchar_t folder[MAX_PATH];
static void clear() {
    wchar_t path[MAX_PATH];
    static const wchar_t* const names[]={L"eq-curves",L"eq-favorite",L"Outputs\\Preview\\eq-session",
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
    puts("PASS saved sounds, names, sessions and damaged files");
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
        check(e.curve.press(h,false,false,false),"grab");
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
    e.curve.press(e.curve.handle(5),false,false,false);e.curve.drag({0,0},false);e.edited();e.curve.cancel();e.dragCancelled();e.apply();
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
    e.choosePreset(1);
    check(!wcscmp(e.title(),L"Warm") && e.clean() && e.enabled && e.saveAs(L"Night",false) && e.kept && !e.saveAs(L"night",false),"save under a name once");
    const Settings warm=e.curve.settings();
    e.compare(true);
    check(e.isB && !e.kept && e.curve.settings().is(warm),"B starts as a copy without the name");
    e.choosePreset(3);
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
    puts("PASS presets, saving, A and B, and reopening");
}

static void devices() {
    clear();
    Pretend pc;
    Editor& e=fresh(pc);
    wchar_t text[TextMax];
    e.choosePreset(1);
    const Settings warm=e.curve.settings();
    e.curve.nudge(0,1,false);e.edited();
    const Settings late=e.curve.settings();
    check(e.show(pc.devices[1].id) && holds(pc,0,late) && !e.curve.settings().shaped() && !e.canUndo(false),"leaving a device saves its last edit and takes no undo along");
    pc.play(pc.devices[1].id);e.picked(pc.devices[1].id,true);
    e.choosePreset(3);
    const Settings electronic=e.curve.settings();
    pc.now=0;e.tick(false);check(!wcscmp(e.id,pc.devices[1].id),"the window waits while you are busy");
    e.status(text);check(wcsstr(text,L"but Windows is playing through Headphones"),"and says where the sound is");
    e.tick(true);check(!wcscmp(e.id,pc.devices[0].id) && e.curve.settings().is(late),"then follows the sound");
    e.show(pc.devices[1].id);e.picked(pc.devices[1].id,false);
    check(e.curve.settings().is(electronic),"each device keeps its own sound");
    settle(e,pc);check(!wcscmp(e.id,pc.devices[1].id),"a device you picked stays until Windows catches up");
    pc.now=1;settle(e,pc);pc.now=0;settle(e,pc);check(!wcscmp(e.id,pc.devices[0].id),"following resumes");
    pc.now=-1;settle(e,pc);check(!wcscmp(e.id,pc.devices[0].id),"no device at all changes nothing");pc.now=0;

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
    e.choosePreset(1);settle(e,pc);
    check(e.stuck && !e.linked && wcsstr(text,L"left it alone") && pc.writes==writes,"an unknown sound is never overwritten");
    pc.devices[0].size=0;

    // A device without Phase is a preview until it is set up.
    pc.now=2;settle(e,pc);e.status(text);
    check(!e.linked && wcsstr(text,L"isn’t set up on Dock & Monitor") && !e.canToggle(),"a device without Phase is a preview");
    e.choosePreset(1);check(pc.writes==writes,"a preview writes nothing");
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
int main(int count,char** words) {
    check(count>1,"a folder for test files");
    MultiByteToWideChar(CP_ACP,0,words[1],-1,folder,MAX_PATH);
    CreateDirectoryW(folder,nullptr);
    if(count>2){if(!strcmp(words[2],"give"))give();else receive();return 0;}
    maths();gestures();adding();volumes();saving();editing();comparing();devices();
    clear();
    return 0;
}
