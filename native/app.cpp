// The native Phase EQ window. -municode selects the Unicode Windows calls.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <stdio.h>
#include <wctype.h>
#include "pc.h"
#include "menu.h"
#include "version.h"
#undef near
using namespace phase;

namespace {
constexpr int MinWidth=520,MinHeight=340;
constexpr double Corner=3,Inner=2; // How round boxes are, and anything highlighted inside one.
constexpr double Bar=28;           // How tall the buttons along the top are.
enum { None, DeviceItem, SoundItem, SideA, SideB, PowerItem, GraphItem, PitchField, LoudField, SharpField, VolumeField, VolumeSlider, FlatItem, UndoItem, StatusItem, HelpItem, NameField, BoxMenu, WindowMenu,
    MenuPanel,AskPanel, AskText, AskNo, AskYes, Dot=100, RowItem=1000 };
enum { CmdRemove=1, CmdResetDb, CmdResetQ, CmdAdd, CmdUndo, CmdRedo, CmdClear, CmdCopy, CmdPaste, CmdSave, CmdSaveAs, CmdLevel, CmdRestore, CmdUpdate, CmdBack,
    CmdBoxCut, CmdBoxCopy, CmdBoxPaste, CmdBoxAll, CmdWindow, CmdWindowLast=CmdWindow+5, CmdKind=50, CmdPreset=100, CmdSaved=200, CmdDelete=500, CmdDevice=800, CmdRename=900 };
enum { WM_ACTIVATEITEM=WM_APP+1, WM_JOBDONE, WM_JOBASK, WM_JOBSAY, WM_SETITEM };
enum { ApplyTimer=1, WatchTimer, NoticeTimer, TipTimer, WidthTimer };
constexpr bool isDot(int id){return id>=Dot && id<Dot+int(MaxBands);}
constexpr bool isRow(int id){return id>=RowItem;}
// Drawn over everything else, and the only thing that can be used while it is there.
constexpr bool onTop(int id){return isRow(id) || (id>=MenuPanel && id<=AskYes);}

// What the "?" in the corner lists. Only the most useful ones: the full set was a wall of text.
struct Shortcut { const wchar_t *what,*how; };
const Shortcut shortcuts[]={{L"Add a dot",L"Pull the line"},{L"Pick a dot",L"Tab"},{L"Louder or quieter",L"↑ ↓"},{L"Lower or higher pitch",L"← →"},{L"Narrower or wider",L"Scroll, or [ ]"},
    {L"Cancel or reset",L"Right-click"},{L"EQ on or off",L"B"},{L"Compare A and B",L"Ctrl+1, Ctrl+2"},{L"Undo",L"Ctrl+Z"}};

template<class T> void drop(T*& p){if(p){p->Release();p=nullptr;}}
bool held(int key){return GetKeyState(key)<0;}
// In milliseconds. Windows' simpler clock only moves every 16 of them, which shows on a fast screen.
double moment(){LARGE_INTEGER t,f;QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);return 1000.*t.QuadPart/f.QuadPart;}
constexpr double PulseFor=420;

// High contrast replaces the colours with the person's own.
struct Palette {
    UINT32 back=0x101419,base=0x090E13,panel=0x151E25,ink=0xF3F5FF,soft=0xA0AFBD,accent=0xADC8FF,second=0x6FE7C9,
        select=0x24534E,line=0x1E2A33,rail=0x405563,hot=0x213039,warn=0xEEC28A,off=0xFF907A,onSelect=0x6FE7C9;
    bool contrast=false;
    void read() {
        HIGHCONTRASTW h={sizeof h,0,nullptr};
        *this=Palette();
        if(!SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof h,&h,0) || !(h.dwFlags&HCF_HIGHCONTRASTON))return;
        const auto sys=[](int i){const COLORREF c=GetSysColor(i);return UINT32(GetRValue(c)<<16|GetGValue(c)<<8|GetBValue(c));};
        contrast=true;
        back=base=panel=sys(COLOR_WINDOW);ink=soft=accent=warn=off=sys(COLOR_WINDOWTEXT);
        second=select=hot=sys(COLOR_HIGHLIGHT);onSelect=sys(COLOR_HIGHLIGHTTEXT);line=rail=sys(COLOR_GRAYTEXT);
    }
} paint_;
COLORREF gdi(UINT32 c){return RGB(c>>16&255,c>>8&255,c&255);}

ID2D1Factory* factory;
IDWriteFactory* writer;
IDWriteTextFormat *centred,*plain,*middle,*strong,*small,*icons,*ends,*heading,*body,*note,*figures;

HRESULT format(const wchar_t* font,float size,DWRITE_FONT_WEIGHT weight,DWRITE_TEXT_ALIGNMENT side,bool wraps,IDWriteTextFormat** out) {
    HRESULT hr=writer->CreateTextFormat(font,nullptr,weight,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"",out);
    if(FAILED(hr))return hr;
    (*out)->SetTextAlignment(side);
    (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    (*out)->SetWordWrapping(wraps?DWRITE_WORD_WRAPPING_WRAP:DWRITE_WORD_WRAPPING_NO_WRAP);
    IDWriteInlineObject* dots=nullptr;
    const DWRITE_TRIMMING trim_={DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
    if(SUCCEEDED(writer->CreateEllipsisTrimmingSign(*out,&dots)))(*out)->SetTrimming(&trim_,dots);
    drop(dots);
    return hr;
}
HRESULT openGraphics() {
    constexpr auto normal=DWRITE_FONT_WEIGHT_NORMAL;
    HRESULT hr=D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,__uuidof(ID2D1Factory),nullptr,(void**)&factory);
    if(SUCCEEDED(hr))hr=DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),(IUnknown**)&writer);
    if(SUCCEEDED(hr))hr=format(L"Consolas",11,normal,DWRITE_TEXT_ALIGNMENT_CENTER,false,&centred);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",13,normal,DWRITE_TEXT_ALIGNMENT_LEADING,false,&plain);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",13,normal,DWRITE_TEXT_ALIGNMENT_CENTER,false,&middle);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",13,DWRITE_FONT_WEIGHT_SEMI_BOLD,DWRITE_TEXT_ALIGNMENT_LEADING,false,&strong);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",12,normal,DWRITE_TEXT_ALIGNMENT_LEADING,true,&small);
    if(SUCCEEDED(hr))hr=format(L"Segoe MDL2 Assets",12,normal,DWRITE_TEXT_ALIGNMENT_CENTER,false,&icons);
    if(SUCCEEDED(hr))hr=format(L"Consolas",11,normal,DWRITE_TEXT_ALIGNMENT_TRAILING,false,&ends);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",16,DWRITE_FONT_WEIGHT_SEMI_BOLD,DWRITE_TEXT_ALIGNMENT_LEADING,true,&heading);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",13,normal,DWRITE_TEXT_ALIGNMENT_LEADING,true,&body);
    if(SUCCEEDED(hr))hr=format(L"Segoe UI",12,normal,DWRITE_TEXT_ALIGNMENT_LEADING,true,&note);
    if(SUCCEEDED(hr))hr=format(L"Consolas",12,normal,DWRITE_TEXT_ALIGNMENT_CENTER,false,&figures);
    if(FAILED(hr))return hr;
    IDWriteTextFormat* const tops[]={heading,body,note};
    for(IDWriteTextFormat* f:tops)f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    return hr;
}
// How much room text takes once it wraps.
Point extent(const wchar_t* text,IDWriteTextFormat* how,double most) {
    IDWriteTextLayout* layout=nullptr;
    DWRITE_TEXT_METRICS m={};
    if(SUCCEEDED(writer->CreateTextLayout(text,UINT32(wcslen(text)),how,float(most),2000,&layout)))layout->GetMetrics(&m);
    drop(layout);
    return {ceil(m.width)+1,ceil(m.height)};
}
double wide(const wchar_t* text,IDWriteTextFormat* how) {
    IDWriteTextLayout* layout=nullptr;
    DWRITE_TEXT_METRICS m={};
    if(SUCCEEDED(writer->CreateTextLayout(text,UINT32(wcslen(text)),how,10000,100,&layout)))layout->GetMetrics(&m);
    drop(layout);
    return ceil(m.widthIncludingTrailingWhitespace)+1;
}

// Everything needed to draw on one target. Rebuilt if the graphics device is lost.
struct Brushes {
    ID2D1SolidColorBrush* solid=nullptr;
    ID2D1LinearGradientBrush* spectrum=nullptr;
    HRESULT open(ID2D1RenderTarget* on) {
        const bool c=paint_.contrast;
        const D2D1_GRADIENT_STOP stops[]={{0,D2D1::ColorF(c?paint_.ink:0xB79CFF)},{.48f,D2D1::ColorF(c?paint_.ink:0x78CBFF)},{1,D2D1::ColorF(c?paint_.ink:0x60F0BF)}};
        ID2D1GradientStopCollection* ramp=nullptr;
        HRESULT hr=on->CreateSolidColorBrush(D2D1::ColorF(paint_.ink),&solid);
        if(SUCCEEDED(hr))hr=on->CreateGradientStopCollection(stops,3,&ramp);
        if(SUCCEEDED(hr))hr=on->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0,0},{1,0}),ramp,&spectrum);
        drop(ramp);
        return hr;
    }
    void close(){drop(solid);drop(spectrum);}
};

// Anything on screen that can be clicked, focused, hovered or read aloud.
struct Item {
    int id;
    Box at;
    bool enabled,focusable;
    wchar_t name[160],value[TextMax],tip[320];
};

struct App;
struct Job {
    enum Kind { List, Play, SetUp, Restore, Update } kind;
    Version newest;
    App* app;
    Device device;
    Devices found;
    wchar_t why[TextMax];
    bool ok,ready,playing;
    bool allow,update; // Needs the Windows setting changed. Already set up.
    bool fix;          // Already set up and up to date. Only that setting is off.
    int code;
};
bool askPerson(App& app,const wchar_t* text,const wchar_t* yes);

struct App {
    HWND window=nullptr,box=nullptr;
    System* pc=nullptr;
    Editor editor;
    Curve& curve=editor.curve;
    ID2D1HwndRenderTarget* target=nullptr;
    Brushes brushes;
    HFONT font=nullptr;
    HBRUSH field=nullptr;
    WNDPROC boxWas=nullptr;
    float scale=1;
    double width=820,height=520;
    // The graphics card made each frame wait for the display and held far more memory.
    D2D1_RENDER_TARGET_TYPE kind=D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    Item items[160];
    unsigned count=0;
    int focus=GraphItem,hover=None,pressed=None,editing=None,tipFor=None;
    bool showFocus=false,ghost=false,inside=false,locked=false;
    bool keys=false;      // The keyboard was used last, not the mouse.
    bool tipShown=false;
    bool widthShown=false; // The width was just changed away from the dot, so show it for a moment.
    bool eatLetter=false; // A key that worked a menu must not also type into the box.
    bool eatRight=false;  // A right-click that cancelled something must not also open a menu.
    ULONGLONG tipGone=0;
    Menu menu;
    wchar_t renaming[NameMax]={};
    bool telling=false;   // The device is about to hear the latest sound.
    ULONGLONG toldAt=0;   // When that wait began.
    unsigned frames=0;    // Really drawn, so that a test can't time nothing.
    // The one question on screen. A bare window holds nothing else.
    bool full=false; // It was maximized last time.
    bool asking=false,bare=false,leaving=false;
    int answer=-1,askOn=AskYes;
    wchar_t askTitle[TextMax]={},askBody[1200]={},askYes[64]={};
    Box card={};
    Job* job=nullptr;
    Devices devices;
    Shelf shelf;
    Point mouse={-1,-1};
    double menuHz=0,wheelLeft=0;
    int menuDot=-1,fieldDot=-1;
    double pulseAt=0;
    ULONGLONG movedAt=0;
    // Tests can answer instead of a person.
    bool (*ask)(App&,const wchar_t*,const wchar_t*)=askPerson;

    bool busy() const {return curve.dragging || curve.pulling || curve.sliding;}

    // ---- what is where

    Item* item(int id){for(unsigned i=0;i<count;++i)if(items[i].id==id)return &items[i];return nullptr;}
    Item& put(int id,Box at,const wchar_t* name,const wchar_t* value=L"",const wchar_t* tip=L"",bool enabled=true,bool focusable=true) {
        Item& i=items[count++];
        i.id=id;i.at=at;i.enabled=enabled;i.focusable=focusable;
        copy(i.name,name);copy(i.value,value);copy(i.tip,tip);
        return i;
    }
    static void decibelText(double db,wchar_t (&out)[32]){
        if(fabs(db)<.05)db=0;
        swprintf(out,32,db>0?L"+%.1f dB":db<0?L"\u2212%.1f dB":L"%.1f dB",fabs(db));
    }
    const wchar_t* powerText() const {
        if(editor.rejected)return L"Reconnecting";
        if(!editor.linked)return editor.id[0] && !editor.stuck?L"Set up":L"Preview";
        if(editor.blocked())return L"Fix";
        return editor.enabled?L"EQ on":L"EQ off";
    }
    // The light by the device name: bright while Phase shapes the sound, dim while it waits for something to play.
    bool light(UINT32& colour) const {
        if(!editor.linked || !editor.enabled)return false;
        if(editor.worried()){colour=paint_.warn;return true;}
        if(editor.health==Health::Running){colour=paint_.second;return true;}
        if(editor.health==Health::Idle){colour=paint_.rail;return true;}
        return false;
    }
    void arrange() {
        wchar_t text[TextMax],a[32],pitch[24];
        count=0;
        if(bare){placeQuestion();return;}
        const double w=width,h=height,right=w-14;
        const double powerW=wide(powerText(),middle)+42,sideW=31;
        const double powerX=right-powerW,sidesX=powerX-10-2*sideW;
        const wchar_t* deviceName=editor.device[0]?editor.device:L"No device";
        // Only there when there is something to clear, and not while a name is typed over it.
        const double flatW=editor.canFlatten() && editing!=NameField?wide(L"Flat",plain)+24:0;
        const double room=sidesX-14-18-(flatW>0?flatW+8:0);
        wchar_t now[TextMax];
        editor.status(now);
        const bool quiet=editor.routine();
        double deviceW=wide(deviceName,strong)+(editor.linked?56:42),soundW=wide(editor.title(),plain)+(editor.clean()?58:72);
        if(deviceW+soundW>room) {
            const double half=room*.52;
            if(deviceW>half)deviceW=fmax(half,room-soundW);
            soundW=fmin(soundW,room-deviceW);
        }
        if(quiet && editor.enabled)swprintf(text,TextMax,L"%ls\n%ls\nClick to play through something else.",deviceName,now);
        else swprintf(text,TextMax,L"%ls\nClick to play through something else.",deviceName);
        put(DeviceItem,{14,8,deviceW,Bar},L"Device",deviceName,text,!locked);
        swprintf(text,TextMax,L"%ls%ls",editor.title(),editor.clean()?L"":L", changes not saved");
        wchar_t tip[320];
        swprintf(tip,320,editor.clean()?L"%ls\nClick for presets and your saved sounds.":editor.kept?
            L"%ls has changes you haven’t saved. Ctrl+S saves them.":L"Not saved yet. Click to save it or load another.",editor.title());
        put(SoundItem,{14+deviceW+8,8,soundW,Bar},L"Sound",text,tip,!locked);
        if(flatW>0)put(FlatItem,{14+deviceW+8+soundW+8,8,flatW,Bar},L"Set to flat",L"",L"Set everything back to zero.\nCtrl+Z brings it back.",!locked);
        put(SideA,{sidesX,10,sideW,Bar-4},L"Version A",editor.isB?L"":L"Playing",L"Hear version A (Ctrl+1)",!locked);
        put(SideB,{sidesX+sideW,10,sideW,Bar-4},L"Version B",editor.isB?L"Playing":L"",
            editor.hasOther?L"Hear version B (Ctrl+2)":L"Make a second version to compare. It starts as a copy of A (Ctrl+2)",!locked);
        const bool fix=editor.blocked(),setUp=fix || (!editor.linked && !editor.rejected && !editor.stuck && editor.id[0]);
        put(PowerItem,{powerX,8,powerW,Bar},editor.linked && !fix?L"EQ":powerText(),editor.linked && !fix?(editor.enabled?L"On":L"Off"):L"",
            fix?L"Windows won’t load Phase while this setting is off.\nRemoving another EQ can turn it off. Click to turn it back on.":
            setUp?L"Phase isn’t on this device yet. Click to set it up.":!editor.linked?L"This is a preview. It doesn’t change your sound.":
            editor.enabled?L"Click to hear the original sound (B)":editor.canToggle()?L"Click to turn EQ back on (B)":L"Nothing to turn off yet. Everything is at zero.",
            !locked && (setUp || editor.canToggle()));
        constexpr double side=48; // The volume has a column of its own, as tall as the graph.
        const Box panel={14,Bar+16,w-36-side,h-Bar-62};
        curve.area={panel.x+43,panel.y+15,fmax(1,panel.w-65),fmax(1,panel.h-45)};
        swprintf(text,TextMax,curve.count==1?L"%u dot":L"%u dots",curve.count);
        put(GraphItem,panel,L"Sound curve",text,L"",!locked);

        const double y=h-39,fh=28;
        double x=right-side,fw;
        decibelText(editor.volume(),a);
        put(VolumeSlider,{x,panel.y,side,panel.h},L"Volume",a,editor.volume()==0?
            L"Volume of the EQ. Windows volume stays as it is.\nPhase softens peaks that would distort.":
            L"Volume of the EQ. Windows volume stays as it is.\nRight-click to set it back to 0.",!locked,false);
        put(VolumeField,{x,y,side,fh},L"Overall volume",a,L"Overall volume of the EQ (preamp), in decibels.\nClick to type, scroll to change it, or right-click for 0.",!locked);
        x-=10;
        if(curve.selected>=0) {
            const Band b=curve.bands[curve.selected];
            swprintf(a,32,L"Q %.2f",b.q);
            fw=58;x-=fw;put(SharpField,{x,y,fw,fh},L"Width",a,b.kind!=Bell?
                L"Width (Q). Higher makes a steeper step.\nClick to type, scroll over the dot, or press [ or ].":
                L"Width (Q). Higher is narrower, so it changes less of the sound.\nClick to type, scroll over the dot, or press [ or ].",!locked);
            decibelText(b.db,a);
            fw=68;x-=fw;put(LoudField,{x,y,fw,fh},L"Loudness",a,L"Loudness (gain). Above 0 is louder, below 0 is quieter.\nClick to type, drag the dot up or down, or press Up or Down.",!locked);
            Editor::hertz(b.hz,pitch);
            fw=76;x-=fw;put(PitchField,{x,y,fw,fh},L"Pitch",pitch,L"Pitch (frequency). Low is bass, high is treble.\nClick to type, drag the dot sideways, or press Left or Right.",!locked);
        }
        copy(text,now);
        put(HelpItem,{14,y+2,24,24},L"Shortcuts",L"",L"Shortcuts");
        constexpr double from=46;
        double space=x-from-12;
        const bool offer=editor.canUndoNotice && editor.canUndo(false);
        if(offer)space-=48;
        // A routine status keeps its words for screen readers but isn't drawn.
        const double sw=quiet?10:fmin(wide(text,small),fmax(space,20));
        put(StatusItem,{from,h-43,sw,36},text,L"",!quiet && wide(text,small)>space?text:L"",true,false);
        if(offer)put(UndoItem,{from+sw+6,y+2,42,24},L"Undo",L"",L"Ctrl+Z");
        for(unsigned i=0;i<curve.count;++i) {
            const Point d=curve.handle(i);
            Editor::hertz(curve.bands[i].hz,pitch);decibelText(curve.bands[i].db,a);
            const unsigned kind=curve.bands[i].kind;
            swprintf(text,TextMax,L"Dot %u of %u, %ls%ls",curve.place(i),curve.count,pitch,kind==Low?L" and everything below":kind==High?L" and everything above":L"");
            if(kind==Bell)swprintf(tip,320,L"%ls   %ls   Q %.2f\nDrag up or down for loudness, sideways for pitch.\nScroll to make it wider or narrower.\nRight-click for more.",pitch,a,curve.bands[i].q);
            else swprintf(tip,320,L"All the %ls, %ls %ls   %ls\nDrag up or down for loudness, sideways to change where it starts.\nScroll for a steeper step. Right-click for more.",
                kind==Low?L"bass":L"treble",kind==Low?L"below":L"above",pitch,a);
            put(Dot+int(i),{d.x-11,d.y-11,22,22},text,a,tip,!locked,false);
        }
        if(menu.count) {
            menu.place(w,h);
            put(MenuPanel,menu.at,menu.owner==DeviceItem?L"Devices":menu.owner==SoundItem?L"Sounds":L"Menu",L"",L"",true,false);
            const double first=menu.at.y+Menu::Edge,last=menu.at.y+menu.at.h-Menu::Edge;
            for(unsigned i=0;i<menu.count && count<sizeof items/sizeof *items;++i) {
                Box b=menu.box(i);
                const double foot=fmin(b.y+b.h,menu.stays(i)?last:menu.split());
                b.y=fmax(b.y,first);b.h=foot-b.y;
                if(b.h<4)continue;
                const Row& r=menu.rows[i];
                put(RowItem+int(i),b,r.text,r.ticked?L"Selected":r.keys,r.more?L"Right-click to rename or delete it, or press Right.":
                    r.cmd==CmdPaste?L"Use a sound someone shared, or a headphone correction such as AutoEq’s.":
                    r.cmd==CmdUpdate?L"Asks GitHub for the newest version. Phase never goes online otherwise.":L"",r.enabled,false);
            }
        }
        if(asking) {
            for(unsigned i=0;i<count;++i)items[i].enabled=false;
            placeQuestion();
        }
        // A control that went away hands its focus to the graph.
        Item* f=item(focus);
        if(!f)focus=GraphItem;
    }
    double cardWidth() const {return bare?width:fmin(470,width-32);}
    double cardHeight() const {
        const double in=cardWidth()-48;
        return 24+extent(askTitle,heading,in).y+(askBody[0]?10+extent(askBody,body,in).y:0)+22+34+20;
    }
    void placeQuestion() {
        if(!asking)return;
        const double w=cardWidth(),h=fmin(cardHeight(),bare?height:height-16),head=extent(askTitle,heading,w-48).y;
        card=bare?Box{0,0,width,height}:Box{floor((width-w)/2),floor((height-h)/2),w,h};
        put(AskPanel,card,askTitle,L"",L"",true,false);
        const double y=card.y+h-54,yes=fmax(88,wide(askYes,middle)+36),no=88,top=card.y+24+head+10;
        if(askBody[0])put(AskText,{card.x+24,top,w-48,fmax(10,y-12-top)},L"Details",L"",L"",true,false);
        put(AskNo,{card.x+w-24-yes-10-no,y,no,34},L"Cancel",L"",L"",true,false);
        put(AskYes,{card.x+w-24-yes,y,yes,34},askYes,L"",L"",true,false);
    }
    // Where the volume knob runs.
    Box track() {
        const Item* i=item(VolumeSlider);
        return i?Box{i->at.x+i->at.w/2-2,curve.area.y,4,curve.area.h}:Box{0,0,1,1};
    }
    // Level with the graph's own scale, because the graph moves with it.
    double knob() const {return clamp(curve.y(curve.lift),curve.area.y,curve.area.y+curve.area.h);}
    int under(Point p) {
        if(asking || menu.count) {
            for(unsigned i=count;i--;)if(onTop(items[i].id) && items[i].at.has(p))return items[i].id;
            return None;
        }
        for(unsigned i=0;i<count;++i)if(items[i].id<Dot && items[i].id!=GraphItem && items[i].at.has(p))return items[i].id;
        Item* g=item(GraphItem);
        return g && g->at.has(p)?GraphItem:None;
    }

    bool widthWanted() const {
        return curve.selected>=0 && (curve.dragging || widthShown || hover==SharpField || editing==SharpField || (showFocus && focus==SharpField) ||
            (inside && hover==GraphItem && curve.hit(mouse)==curve.selected));
    }

    // ---- drawing

    HRESULT render(ID2D1RenderTarget* on,Brushes& with,float px) {
        const auto paint=[&](UINT32 colour,float opacity=1){with.solid->SetColor(D2D1::ColorF(colour,opacity));return with.solid;};
        const auto rect=[](Box b){return D2D1_RECT_F{float(b.x),float(b.y),float(b.x+b.w),float(b.y+b.h)};};
        // Clipping took 15 times as long as the words themselves. Long lines end in dots anyway, so
        // only text that wraps into a box of fixed height needs it.
        const auto say=[&](const wchar_t* text,IDWriteTextFormat* how,Box in,UINT32 colour,float opacity=1,bool clip=false){
            on->DrawText(text,UINT32(wcslen(text)),how,rect(in),paint(colour,opacity),clip?D2D1_DRAW_TEXT_OPTIONS_CLIP:D2D1_DRAW_TEXT_OPTIONS_NONE);
        };
        const auto label=[&](const wchar_t* text,double x,double y){say(text,centred,{x-50,y-10,100,20},paint_.soft);};
        const auto block=[&](Box b,double r,UINT32 colour,float opacity=1){on->FillRoundedRectangle({rect(b),float(r),float(r)},paint(colour,opacity));};
        const auto ring=[&](Box b,double r,UINT32 colour,float t=1){on->DrawRoundedRectangle({rect({b.x+.5,b.y+.5,b.w-1,b.h-1}),float(r),float(r)},paint(colour),t);};
        // One whole number of pixels, centred on a pixel, at every display scale.
        const float thick=fmaxf(1,floorf(px))/px,half=thick*px/2;
        const auto snap=[&](double v){return (floorf(float(v)*px)+(half-floorf(half)))/px;};
        const Curve& c=curve;
        const auto across=[&](double y,UINT32 colour){on->DrawLine({snap(c.area.x),snap(y)},{snap(c.area.x+c.area.w),snap(y)},paint(colour),thick);};
        const auto down=[&](double x,UINT32 colour){on->DrawLine({snap(x),snap(c.area.y)},{snap(x),snap(c.area.y+c.area.h)},paint(colour),thick);};
        const auto chevron=[&](Box b,UINT32 colour){say(L"\uE70D",icons,{b.x+b.w-26,b.y,20,b.h},colour);};
        const auto state=[&](const Item& i,UINT32 fill) {
            const bool hot=i.enabled && ((hover==i.id && (pressed==None || pressed==i.id)) || (menu.count && menu.owner==i.id));
            block(i.at,Corner,hot?paint_.hot:fill);
            return hot && paint_.contrast?paint_.onSelect|0xFF000000:0; // Black is a colour too, and 0 means none.
        };
        // Menus, questions and tooltips sit on top of everything.
        const auto shade=[&](Box b,double r){if(!paint_.contrast)for(int k=3;k;--k)block({b.x-k,b.y-k+3,b.w+2*k,b.h+2*k},r+k,0,.14f);};
        // A sound's curve, small, in the graph's own colours.
        const auto sketch=[&](const Row& r,Box b,bool bright,UINT32 ink) {
            ID2D1PathGeometry* shape=nullptr;
            ID2D1GeometrySink* path=nullptr;
            const float middle_=float(b.y+b.h/2);
            on->DrawLine({float(b.x),snap(middle_)},{float(b.x+b.w),snap(middle_)},paint(paint_.contrast?ink:paint_.rail,.5f),thick);
            if(SUCCEEDED(factory->CreatePathGeometry(&shape)) && SUCCEEDED(shape->Open(&path))) {
                for(unsigned i=0;i<=Row::Steps;++i) {
                    const D2D1_POINT_2F p={float(b.x+b.w*i/Row::Steps),float(middle_-r.shape[i]*b.h/2)};
                    if(i)path->AddLine(p);else path->BeginFigure(p,D2D1_FIGURE_BEGIN_HOLLOW);
                }
                path->EndFigure(D2D1_FIGURE_END_OPEN);
                if(SUCCEEDED(path->Close())) {
                    if(paint_.contrast)on->DrawGeometry(shape,paint(ink),1.5f);
                    else {
                        with.spectrum->SetStartPoint({float(b.x),0});
                        with.spectrum->SetEndPoint({float(b.x+b.w),0});
                        with.spectrum->SetOpacity(bright?1:.65f);
                        on->DrawGeometry(shape,with.spectrum,1.5f);
                    }
                }
            }
            drop(path);drop(shape);
        };
        const auto front=[&] {
            if(menu.count) {
                const Box& m=menu.at;
                shade(m,Corner);block(m,Corner,paint_.panel);ring(m,Corner,paint_.rail);
                const double split=menu.split();
                on->PushAxisAlignedClip({float(m.x),float(m.y+Menu::Edge),float(m.x+m.w),float(split)},D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                for(unsigned i=0;i<menu.count;++i) {
                    const Row& r=menu.rows[i];
                    const Box b=menu.box(i);
                    if(menu.pinned && i==menu.count-menu.pinned) { // The rest stays put below what scrolls.
                        on->PopAxisAlignedClip();
                        on->PushAxisAlignedClip({float(m.x),float(split),float(m.x+m.w),float(m.y+m.h-Menu::Edge)},D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    }
                    if(b.y>m.y+m.h || b.y+b.h<m.y)continue;
                    if(r.rule)on->DrawLine({float(m.x+1),snap(b.y-Menu::Gap/2)},{float(m.x+m.w-1),snap(b.y-Menu::Gap/2)},paint(paint_.contrast?paint_.ink:paint_.rail,.6f),thick);
                    const bool hot=r.enabled && menu.current==int(i);
                    if(hot)block(b,Inner,paint_.hot);
                    const UINT32 ink=!r.enabled?(paint_.contrast?paint_.line:paint_.soft):hot && paint_.contrast?paint_.onSelect:paint_.ink;
                    const UINT32 mark=hot && paint_.contrast?paint_.onSelect:paint_.contrast?ink:paint_.second;
                    const float opacity=r.enabled || paint_.contrast?1:.6f;
                    // The one in use has a bar at its edge and heavier letters, so it never rests on colour alone.
                    if(r.ticked)block({b.x,b.y+4,3,b.h-8},1,mark);
                    if(r.cmd==CmdBack)say(L"\uE76B",icons,{b.x+4,b.y,20,b.h},mark);
                    const double in=r.cmd==CmdBack?26:Menu::Indent;
                    const double end=r.keys[0]?wide(r.keys,ends)+18:r.drawn?menu.aside()+Menu::Shape+10:6;
                    say(r.text,r.ticked || r.cmd==CmdBack?strong:plain,{b.x+in,b.y,b.w-in-end,b.h},r.ticked?mark:ink,opacity);
                    if(r.keys[0])say(r.keys,ends,{b.x+b.w-end,b.y,end-10,b.h},hot && paint_.contrast?ink:paint_.soft,opacity);
                    if(r.drawn)sketch(r,{b.x+b.w-menu.aside()-Menu::Shape,b.y+4,Menu::Shape,b.h-8},hot || r.ticked,ink);
                    if(r.more && hot)say(L"\uE712",icons,{b.x+b.w-26,b.y,22,b.h},mark);
                }
                on->PopAxisAlignedClip();
                const double full=menu.tall()+2*Menu::Edge;
                if(full>m.h+.5) {
                    const double run=split-m.y-9,size=fmax(20,run*run/(run+full-m.h));
                    block({m.x+m.w-5,m.y+6+(run-size)*menu.scroll/(full-m.h),3,size},1.5,paint_.rail);
                }
            }
            if(asking) {
                if(!bare) {
                    on->FillRectangle({0,0,float(width),float(height)},paint(paint_.back,.7f));
                    shade(card,Corner);block(card,Corner,paint_.panel);ring(card,Corner,paint_.rail);
                }
                const double in=card.w-48;
                say(askTitle,heading,{card.x+24,card.y+24,in,extent(askTitle,heading,in).y},paint_.ink);
                if(const Item* i=item(AskText))say(askBody,body,i->at,paint_.contrast?paint_.ink:0xC9D3DE,1,true);
                if(const Item* i=item(AskNo)){const UINT32 over=state(*i,paint_.contrast || bare?paint_.panel:paint_.line);say(i->name,middle,i->at,over?over:paint_.ink);}
                if(const Item* i=item(AskYes)) {
                    const bool hot=hover==AskYes;
                    block(i->at,Corner,paint_.select);
                    if(hot || paint_.contrast)ring(i->at,Corner,paint_.contrast?paint_.ink:paint_.second);
                    say(i->name,middle,i->at,paint_.onSelect);
                }
                if(showFocus)if(const Item* i=item(askOn))ring({i->at.x-3,i->at.y-3,i->at.w+6,i->at.h+6},Corner+2,paint_.accent,1.5f);
            }
            const Item* i=tipShown?item(tipFor):nullptr;
            if(i && i->id==HelpItem) {
                constexpr double row=20,column=216,in=12;
                const double h=sizeof shortcuts/sizeof *shortcuts*row+2*in-6;
                const Box b={6,fmax(6,i->at.y-8-h),column+2*in,h};
                shade(b,Corner);block(b,Corner,paint_.panel);ring(b,Corner,paint_.rail);
                Box at={b.x+in,b.y+in-3,column,row};
                for(const Shortcut& s:shortcuts){say(s.what,small,at,paint_.ink);say(s.how,ends,at,paint_.soft);at.y+=row;}
            } else if(i && i->tip[0]) {
                const Point size=extent(i->tip,note,300);
                Box b={i->at.x,i->at.y+i->at.h+8,size.x+20,size.y+14};
                if(isRow(i->id)) {
                    // Beside the menu, so it never covers the next row.
                    b.y=i->at.y;b.x=menu.at.x+menu.at.w+6;
                    if(b.x+b.w>width-6)b.x=menu.at.x-6-b.w;
                    if(b.x<6)return;
                } else if(i->id==VolumeSlider) {
                    b.x=i->at.x-6-b.w;b.y=knob()-b.h/2; // Beside the knob.
                } else {
                    if(b.y+b.h>height-6)b.y=i->at.y-8-b.h;
                    b.x=fmax(6,fmin(b.x,width-6-b.w));
                }
                b.y=fmax(6,fmin(b.y,height-6-b.h));
                shade(b,Corner);block(b,Corner,paint_.contrast?paint_.panel:paint_.line);ring(b,Corner,paint_.rail);
                say(i->tip,note,{b.x+10,b.y+6,b.w-19,b.h-8},paint_.ink);
            }
        };

        on->Clear(D2D1::ColorF(paint_.back));
        if(bare){front();return S_OK;}
        wchar_t text[TextMax];
        if(Item* i=item(DeviceItem)) {
            const UINT32 over=state(*i,paint_.panel);
            const double lead=editor.linked?14:0;
            UINT32 lit;
            if(light(lit))on->FillEllipse({{float(i->at.x+15),float(i->at.y+i->at.h/2)},3.5f,3.5f},paint(lit));
            say(i->value,strong,{i->at.x+12+lead,i->at.y,i->at.w-38-lead,i->at.h},over?over:paint_.ink);
            chevron(i->at,over?over:paint_.second);
        }
        if(Item* i=item(SoundItem)) {
            const UINT32 over=state(*i,paint_.panel);
            const bool clean=editor.clean();
            if(editing!=NameField)say(editor.title(),plain,{i->at.x+12,i->at.y,i->at.w-(clean?38:52),i->at.h},over?over:paint_.ink);
            if(!clean && editing!=NameField)on->FillEllipse({{float(i->at.x+i->at.w-33),float(i->at.y+i->at.h/2)},3,3},paint(over?over:paint_.accent));
            if(editing!=NameField)chevron(i->at,over?over:paint_.second);
        }
        if(Item* i=item(FlatItem)){const UINT32 over=state(*i,paint_.panel);say(L"Flat",middle,i->at,over?over:paint_.second);}
        Item *sa=item(SideA),*sb=item(SideB);
        if(sa && sb) {
            block({sa->at.x-2,sa->at.y-2,2*sa->at.w+4,sa->at.h+4},Corner,paint_.panel);
            for(Item* i:pairOf(sa,sb)) {
                const bool current=(i->id==SideB)==editor.isB,hot=hover==i->id && i->enabled;
                if(current || hot)block(i->at,Inner,current?paint_.select:paint_.hot);
                say(i->id==SideA?L"A":L"B",middle,i->at,(current || hot) && paint_.contrast?paint_.onSelect:current?paint_.second:paint_.soft);
            }
        }
        if(Item* i=item(PowerItem)) {
            const bool fix=editor.blocked(),offer=(!editor.linked || fix) && i->enabled;
            const UINT32 over=state(*i,editor.enabled || offer?paint_.select:paint_.panel);
            const UINT32 colour=over?over:editor.enabled || offer?paint_.onSelect:editor.canToggle()?paint_.off:paint_.soft;
            say(fix?L"\uE7BA":editor.linked?L"\uE7E8":offer?L"\uE710":L"\uE7B3",icons,{i->at.x+9,i->at.y,18,i->at.h},colour);
            say(powerText(),plain,{i->at.x+32,i->at.y,i->at.w-34,i->at.h},colour);
        }

        const Item* graph=item(GraphItem);
        block(graph->at,Corner,paint_.base);
        const double bottom=c.area.y+c.area.h;
        static const int marks[]={20,50,100,200,500,1000,2000,5000,10000,20000};
        for(int hz:marks) {
            down(c.x(hz),paint_.line);
            swprintf(text,TextMax,hz>=1000?L"%dk":L"%d",hz>=1000?hz/1000:hz);
            label(text,c.x(hz),bottom+14);
        }
        const int parts=c.area.h>=400 && fmod(c.range,4)==0?4:2;
        for(int i=-parts;i<=parts;++i) {
            const double db=c.range*i/parts;
            across(c.y(db),i?paint_.line:paint_.rail);
            swprintf(text,TextMax,i?L"%+g":L"%g",db);
            label(text,graph->at.x+20,c.y(db));
        }
        label(L"loud",graph->at.x+20,c.area.y+15);
        label(L"quiet",graph->at.x+20,bottom-15);
        on->PushAxisAlignedClip({float(c.area.x-12),float(c.area.y-12),float(c.area.x+c.area.w+12),float(bottom+12)},D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        // How much of the sound the selected dot moves. A flat dot has no shape to show it,
        // so without this, scrolling would change its width and nothing on the graph. It's only
        // there while the dot is in use.
        if(widthWanted()) {
            const unsigned s=unsigned(c.selected);
            const double hz=c.bands[s].hz,by=c.reaches(s);
            const float edges[]={float(fmax(c.x(hz/by),c.area.x)),float(fmin(c.x(hz*by),c.area.x+c.area.w))};
            on->FillRectangle({edges[0],float(c.area.y),edges[1],float(bottom)},paint(paint_.second,.10f));
            for(float edge:edges)on->DrawLine({edge,float(c.area.y)},{edge,float(bottom)},paint(paint_.second,.7f),1);
        }
        // The dot follows the whole curve. Show what the selected one does by itself as well.
        HRESULT hr=S_OK;
        if(c.selected>=0 && (c.count>1 || c.bands[c.selected].kind!=Bell)) {
            double own[Curve::Steps+1];
            for(unsigned i=0;i<=Curve::Steps;++i)own[i]=c.alone(unsigned(c.selected),20*pow(1000,double(i)/Curve::Steps));
            if(widthWanted())down(c.x(c.bands[c.selected].hz),paint_.rail);
            ID2D1PathGeometry* bell=nullptr;
            hr=trace(own,&bell);
            if(SUCCEEDED(hr)){on->FillGeometry(bell,paint(paint_.second,.13f));on->DrawGeometry(bell,paint(paint_.second,.48f),1);}
            drop(bell);
        }
        ID2D1PathGeometry* wave=nullptr;
        if(SUCCEEDED(hr))hr=trace(c.line,&wave);
        if(SUCCEEDED(hr)) {
            with.spectrum->SetStartPoint({float(c.area.x),0});
            with.spectrum->SetEndPoint({float(c.area.x+c.area.w),0});
            with.spectrum->SetOpacity(.12f);on->FillGeometry(wave,with.spectrum);
            with.spectrum->SetOpacity(1);on->DrawGeometry(wave,with.spectrum,ghost?3.2f:2.2f);
        }
        drop(wave);
        for(unsigned j=0;j<c.count;++j) {
            const unsigned i=(unsigned(c.selected+1)+j)%c.count; // The selected dot goes on top.
            const bool mine=int(i)==c.selected;
            const Point h=c.handle(i);
            const D2D1_POINT_2F at={float(h.x),float(h.y)};
            if(mine) {
                const double age=pulseAt?clamp((moment()-pulseAt)/PulseFor,0,1):1;
                const float r=float(11+13*(1-age)*(1-age));
                on->FillEllipse({at,r,r},paint(paint_.select));
                if(focus==GraphItem && showFocus)on->DrawEllipse({at,14,14},paint(paint_.accent),1.5f);
            }
            on->FillEllipse({at,5,5},paint(mine?(paint_.contrast?paint_.onSelect:paint_.second):paint_.panel));
            on->DrawEllipse({at,5,5},paint(mine?paint_.ink:paint_.accent),2);
        }
        const unsigned end=c.end(mouse);
        const double gx=end==Low?c.area.x:end==High?c.area.x+c.area.w:mouse.x,gy=c.y(c.total(c.hz(gx)));
        if(ghost) {
            on->FillEllipse({{float(gx),float(gy)},5,5},paint(paint_.panel,.8f));
            on->DrawEllipse({{float(gx),float(gy)},5,5},paint(paint_.accent,.75f),2);
        }
        on->PopAxisAlignedClip();
        if(ghost) {
            const wchar_t* hint=c.pulling?L"Now pull up or down":end==Low?L"Pull to change all the bass":end==High?L"Pull to change all the treble":L"Pull to add a dot";
            const double hw=wide(hint,small)+16;
            const Box tag={clamp(gx-hw/2,c.area.x,c.area.x+c.area.w-hw),gy-40<c.area.y?gy+16:gy-40,hw,24};
            block(tag,Corner,paint_.panel);ring(tag,Corner,paint_.rail);
            say(hint,small,{tag.x+8,tag.y,tag.w-8,tag.h},paint_.ink);
        }

        static const int fields[]={PitchField,LoudField,SharpField,VolumeField};
        for(int id:fields)if(Item* i=item(id)) {
            const bool hot=hover==id && i->enabled && editing!=id;
            // The volume number only shows once it's moved, or while it's being changed.
            if(id==VolumeField && editor.volume()==0 && !hot && editing!=id && !c.sliding && !(showFocus && focus==id))continue;
            if(hot || editing==id){block(i->at,Inner,editing==id?paint_.base:paint_.hot);ring(i->at,Inner,editing==id?paint_.accent:paint_.rail);}
            if(editing==id)continue;
            const UINT32 colour=hot && paint_.contrast?paint_.onSelect:id!=VolumeField?paint_.ink:
                editor.volume()==0?paint_.soft:paint_.second;
            copy(text,i->value);
            if(id==VolumeField)if(wchar_t* unit=wcsstr(text,L" dB"))*unit=0; // The scale beside it has no room either.
            say(text,figures,i->at,colour);
        }
        if(const Item* i=item(VolumeSlider)) {
            const Box t=track();
            const double zero=c.y(0),at=knob(),mid=t.x+t.w/2;
            const bool hot=c.sliding || (hover==VolumeSlider && i->enabled);
            block(i->at,Corner,paint_.base);
            say(L"\uE767",icons,{i->at.x,t.y+t.h+4,i->at.w,20},hot?paint_.ink:paint_.soft);
            block(t,2,paint_.rail); // As tall as the graph, whose top is +12 too.
            block({mid-6,zero-1,12,2},1,paint_.rail);
            if(at!=zero)block({t.x,fmin(zero,at),t.w,fabs(at-zero)},2,paint_.second);
            const float r=hot?7:6;
            on->FillEllipse({{float(mid),float(at)},r,r},paint(hot?paint_.second:paint_.ink));
        }
        if(const Item* i=item(HelpItem)) {
            const bool hot=hover==HelpItem || (tipShown && tipFor==HelpItem);
            say(L"?",middle,i->at,hot?paint_.ink:paint_.soft,hot || paint_.contrast?1:.65f);
        }
        if(Item* i=item(StatusItem))if(!editor.routine())say(i->name,small,i->at,editor.worried()?paint_.warn:paint_.soft,1,true);
        if(Item* i=item(UndoItem)){const UINT32 over=state(*i,paint_.panel);say(L"Undo",middle,i->at,over?over:paint_.second);}
        if(showFocus && !editing && focus!=GraphItem)if(Item* i=item(focus))ring({i->at.x-2,i->at.y-2,i->at.w+4,i->at.h+4},Corner+1,paint_.accent,1.5f);
        if(showFocus && focus==GraphItem && !curve.count)ring(graph->at,Corner,paint_.accent,1.5f);
        front();
        return hr;
    }
    struct Pair { Item* list[2]; Item** begin(){return list;} Item** end(){return list+2;} };
    static Pair pairOf(Item* a,Item* b){return {{a,b}};}
    HRESULT trace(const double* values,ID2D1PathGeometry** out) const {
        ID2D1GeometrySink* path=nullptr;
        HRESULT hr=factory->CreatePathGeometry(out);
        if(SUCCEEDED(hr))hr=(*out)->Open(&path);
        if(FAILED(hr))return hr;
        const Box& a=curve.area;
        const float zero=float(curve.y(curve.lift)); // The volume moves the shape and what it stands on.
        path->SetFillMode(D2D1_FILL_MODE_WINDING);
        path->BeginFigure({float(a.x),zero},D2D1_FIGURE_BEGIN_FILLED);
        for(unsigned i=0;i<=Curve::Steps;++i) {
            path->SetSegmentFlags(i?D2D1_PATH_SEGMENT_NONE:D2D1_PATH_SEGMENT_FORCE_UNSTROKED);
            path->AddLine({float(a.x+a.w*i/Curve::Steps),float(curve.y(values[i]+curve.lift))});
        }
        path->SetSegmentFlags(D2D1_PATH_SEGMENT_FORCE_UNSTROKED);
        path->AddLine({float(a.x+a.w),zero});
        path->EndFigure(D2D1_FIGURE_END_OPEN);
        hr=path->Close();
        drop(path);
        return hr;
    }
    void redraw(){if(window)InvalidateRect(window,nullptr,FALSE);}
    void lose(){brushes.close();drop(target);}
    void measure() {
        RECT r;GetClientRect(window,&r);
        const float was=scale;
        scale=GetDpiForWindow(window)/96.f;
        if(!r.right || !r.bottom)return;
        width=r.right/scale;height=r.bottom/scale;
        if(target) {
            target->SetDpi(96*scale,96*scale);
            if(FAILED(target->Resize({UINT32(r.right),UINT32(r.bottom)})))lose();
        }
        if(font && scale!=was){DeleteObject(font);font=nullptr;}
        if(!font)font=CreateFontW(-int(13*scale+.5),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        arrange();
        if(editing)placeBox();
        redraw();
    }
    HRESULT paint() {
        RECT r;GetClientRect(window,&r);
        if(!r.right || !r.bottom)return S_OK;
        HRESULT hr=S_OK;
        if(!target) {
            hr=factory->CreateHwndRenderTarget(D2D1::RenderTargetProperties(kind,D2D1::PixelFormat(),96*scale,96*scale),
                D2D1::HwndRenderTargetProperties(window,{UINT32(r.right),UINT32(r.bottom)},D2D1_PRESENT_OPTIONS_IMMEDIATELY),&target);
            if(SUCCEEDED(hr))hr=brushes.open(target);
        }
        if(SUCCEEDED(hr)) {
            arrange();
            target->BeginDraw();
            const HRESULT drawn=render(target,brushes,scale);
            hr=target->EndDraw();
            if(SUCCEEDED(hr))hr=drawn;
            frames+=SUCCEEDED(hr);
        }
        if(FAILED(hr))lose();
        return hr;
    }

    // ---- what changed, and telling everyone

    void access(int id,bool focusMoved=false); // Screen readers. See access.h.
    void announce(int id,bool opened);         // A menu or question came or went.
    // Send the sound within 20 ms. Starting that wait afresh on every move kept a steady drag silent until it paused.
    void tell() {
        if(!editor.pending || telling)return;
        telling=SetTimer(window,ApplyTimer,20,nullptr);
        toldAt=GetTickCount64();
    }
    void told(){KillTimer(window,ApplyTimer);telling=false;}
    // Windows sends a timer only when nothing else is waiting. During a drag or the glow, something always is.
    void due(){if(telling && GetTickCount64()-toldAt>=20){told();editor.apply();refresh();}}
    // After any edit. The device hears about it a moment later.
    void touched(bool step=false) {
        const bool changed=editor.edited(step);
        tell();
        if(changed)access(curve.selected>=0?Dot+curve.selected:GraphItem);
        refresh();
    }
    void refresh() {
        static wchar_t last[TextMax];
        wchar_t now[TextMax];
        arrange();
        editor.status(now);
        if(wcscmp(last,now)){copy(last,now);access(StatusItem);if(editor.notice[0])SetTimer(window,NoticeTimer,9000,nullptr);}
        redraw();
    }
    void pulse() {
        BOOL motion=TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0);
        if(!motion || paint_.contrast)return;
        pulseAt=moment();
        redraw();
    }
    // The next picture of the glow, when the screen is ready for one. A timer can't do this: it
    // stops near 64 a second, whatever the screen can show.
    void animate() {
        if(!pulseAt)return;
        if(moment()-pulseAt>PulseFor)pulseAt=0;
        else if(FAILED(DwmFlush()))Sleep(4);
        redraw();
    }
    void moveFocus(int id) {
        if(!item(id))return;
        focus=id;
        access(id==GraphItem && curve.selected>=0?Dot+curve.selected:id,true);
        redraw();
    }
    // Tab. Through the dots as they stand on the graph, then on to the buttons and round again.
    void step(bool back) {
        arrange();
        if(focus==GraphItem) {
            const int next=curve.beside(back?-1:1);
            if(next>=0){pick(next);return;}
        }
        int at=-1,order[16];
        unsigned n=0;
        static const int all[]={GraphItem,PitchField,LoudField,SharpField,VolumeField,HelpItem,UndoItem,DeviceItem,SoundItem,FlatItem,SideA,SideB,PowerItem};
        for(int id:all)if(Item* i=item(id))if(i->enabled && i->focusable){if(id==focus)at=int(n);order[n++]=id;}
        if(!n)return;
        const int to=order[(at+int(n)+(back?-1:1))%int(n)];
        // Going back in from the numbers keeps the dot they belong to.
        if(to==GraphItem && !back && curve.count){focus=to;pick(curve.beside(-1,true));}
        else moveFocus(to);
    }
    // [ and ]. Whatever has the keyboard, they belong to the picked dot.
    void widen(int way,bool fine) {
        if(asking || menu.count || editing || locked || busy() || curve.selected<0)return;
        keys=true;
        hideTip();
        if(curve.nudge(0,0,fine,-way))touched(true);
        showWidth();
    }
    void showWidth(){widthShown=true;SetTimer(window,WidthTimer,900,nullptr);redraw();}
    void pick(int dot) {
        if(dot<0 || dot>=int(curve.count))return;
        curve.selected=dot;editor.stepsEnded();pulse();
        access(Dot+dot,true);refresh();
    }

    // ---- actions

    void activate(int id) {
        Item* i=item(id);
        if(!i || !i->enabled)return;
        if(isRow(id)){chooseRow(unsigned(id-RowItem),false);return;}
        closeMenu();
        if(isDot(id)){focus=GraphItem;pick(id-Dot);return;}
        switch(id) {
            case AskNo:case AskYes:answer=id==AskYes;break;
            case DeviceItem:start(Job::List);break;
            case SoundItem:menuFor(SoundItem);break;
            case SideA:case SideB:finishBox(true);editor.compare(id==SideB);pulse();access(SideA);access(SideB);refresh();break;
            case PowerItem:
                if(editor.linked && !editor.blocked()){editor.toggle();access(PowerItem);refresh();}
                else {Device d;copy(d.id,editor.id);copy(d.name,editor.device);start(Job::SetUp,&d);}
                break;
            case PitchField:case LoudField:case SharpField:case VolumeField:openBox(id);break;
            case FlatItem:
                finishBox(true);editor.flatten();pulse();
                if(focus==FlatItem)focus=SoundItem; // The button has done its work and goes away.
                touched();access(SoundItem);
                break;
            case UndoItem:command(CmdUndo);break;
            case HelpItem:showHelp();break;
            case GraphItem:moveFocus(GraphItem);break;
        }
    }
    void command(int cmd) {
        if(cmd>=CmdWindow && cmd<=CmdWindowLast) {
            static const WPARAM what[]={SC_RESTORE,SC_MAXIMIZE,SC_MINIMIZE,SC_MOVE,SC_SIZE,SC_CLOSE};
            PostMessageW(window,WM_SYSCOMMAND,what[cmd-CmdWindow],0);
            return;
        }
        if(cmd>=CmdBoxCut && cmd<=CmdBoxAll) {
            if(!box)return;
            if(cmd==CmdBoxAll)SendMessageW(box,EM_SETSEL,0,-1);
            else SendMessageW(box,cmd==CmdBoxCut?WM_CUT:cmd==CmdBoxCopy?WM_COPY:WM_PASTE,0,0);
            return;
        }
        if(!cmd || locked)return;
        if(cmd==CmdUpdate){start(Job::Update);return;}
        if(cmd>=CmdRename) {
            const unsigned i=unsigned(cmd-CmdRename);
            if(i<shelf.count)openBox(NameField,shelf.list[i].name);
            return;
        }
        if(cmd>=CmdDevice) {
            const unsigned i=unsigned(cmd-CmdDevice);
            if(i<devices.count)choose(devices.list[i]);
            return;
        }
        if(cmd>=CmdDelete) {
            const unsigned i=unsigned(cmd-CmdDelete);
            if(i>=shelf.count)return;
            wchar_t text[TextMax];
            swprintf(text,TextMax,L"Delete “%ls”? This can’t be undone.",shelf.list[i].name);
            if(ask(*this,text,L"Delete"))editor.forget(shelf.list[i].name);
        }
        else if(cmd>=CmdSaved){if(unsigned(cmd-CmdSaved)<shelf.count){editor.chooseSaved(shelf.list[cmd-CmdSaved]);pulse();}}
        else if(cmd>=CmdPreset){if(unsigned(cmd-CmdPreset)<PresetCount){editor.choosePreset(unsigned(cmd-CmdPreset));pulse();}}
        else if(cmd>=CmdKind){if(menuDot>=0 && menuDot<int(curve.count)){curve.selected=menuDot;if(curve.reshape(unsigned(cmd-CmdKind)))pulse();}}
        else switch(cmd) {
            case CmdRemove:editor.removeDot(menuDot);break;
            case CmdResetDb:case CmdResetQ:
                if(menuDot<0 || menuDot>=int(curve.count))break;
                curve.selected=menuDot;
                {Band b=curve.bands[menuDot];if(cmd==CmdResetDb)b.db=0;else b.q=plainQ(b.kind);curve.replace(b);}
                break;
            case CmdAdd:if(curve.add(menuHz)){focus=GraphItem;pulse();}break;
            case CmdPaste:pasteText();break;
            case CmdUndo:case CmdRedo:editor.undo(cmd==CmdRedo);break;
            case CmdClear:editor.removeFlat();break;
            case CmdCopy:copyText();break;
            case CmdSave:if(!editor.save())openBox(NameField);break;
            case CmdSaveAs:openBox(NameField);break;
            case CmdLevel:curve.volume(0);break;
            case CmdRestore:
                if(ask(*this,L"Remove Phase from all your devices and put the original sound back?\n\n"
                    L"Sound will stop for a moment and Windows will ask for permission. Your saved sounds are kept.",L"Remove"))start(Job::Restore);
                break;
        }
        touched();
        access(SoundItem);
    }
    void pasteText() {
        static wchar_t text[16384];
        text[0]=0;
        if(!OpenClipboard(window)){editor.say(L"Couldn’t paste. Try again.");return;}
        if(HGLOBAL h=GetClipboardData(CF_UNICODETEXT))if(const void* from=GlobalLock(h)) {
            const size_t n=GlobalSize(h)/sizeof(wchar_t);
            // Anything longer isn't one sound. Part of it must not be taken for the whole.
            if(n && n<16384){memcpy(text,from,n*sizeof(wchar_t));text[n]=0;}
            GlobalUnlock(h);
        }
        CloseClipboard();
        editor.paste(readText(text));
        pulse();
    }
    void copyText() {
        wchar_t text[2048];
        const int n=writeText(curve.settings(),text);
        bool ok=OpenClipboard(window);
        if(ok) {
            HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE,size_t(n+1)*sizeof(wchar_t));
            void* to=h?GlobalLock(h):nullptr;
            ok=to!=nullptr;
            if(ok){memcpy(to,text,size_t(n+1)*sizeof(wchar_t));GlobalUnlock(h);EmptyClipboard();ok=SetClipboardData(CF_UNICODETEXT,h)!=nullptr;}
            CloseClipboard();
        }
        editor.say(ok?L"Copied the settings as text.":L"Couldn’t copy. Try again.");
    }

    // ---- menus. Drawn by Phase, inside the window. See menu.h.

    // `about` is the saved sound whose own page to show.
    void build(int id,int about=-1) {
        Menu& m=menu;
        m.clear();
        wchar_t text[TextMax],pitch[24];
        if(id==DeviceItem) {
            if(!devices.count || devices.list[0].away)m.add(0,L"No speakers or headphones are connected",false);
            for(unsigned i=0;i<devices.count;++i) {
                const Device& d=devices.list[i];
                Row& r=m.add(CmdDevice+int(i),d.name,!d.away,!wcscmp(d.id,editor.id));
                if(d.away || d.playing)copy(r.keys,d.away?L"Not connected":L"Playing");
            }
            m.rule();
            if(pc->removable())m.add(CmdRestore,L"Remove Phase…");
            m.add(CmdUpdate,L"Check for updates");
            m.add(0,L"Phase EQ " PHASE_VERSION,false);
        } else if(id==SoundItem && about>=0) {
            m.page=about;
            m.add(CmdBack,shelf.list[about].name);
            m.rule();
            m.add(CmdRename+about,L"Rename…");
            m.add(CmdDelete+about,L"Delete…");
        } else if(id==SoundItem) {
            const wchar_t* preset=editor.preset();
            const auto offer=[&](unsigned i) {
                Settings s;
                s.count=presets[i].count;memcpy(s.bands,presets[i].bands,sizeof(Band)*s.count);
                m.add(CmdPreset+int(i),presets[i].name,true,preset && !wcscmp(preset,presets[i].name)).draw(s);
            };
            // Flat, then the person's own, then ours. What you do with them is always in view.
            offer(0);
            const Kept read=editor.library.read(shelf);
            for(unsigned i=1;i<shelf.count;++i)for(unsigned j=i;j && CompareStringEx(LOCALE_NAME_USER_DEFAULT,NORM_IGNORECASE,shelf.list[j].name,-1,
                shelf.list[j-1].name,-1,nullptr,nullptr,0)==CSTR_LESS_THAN;--j){const Entry t=shelf.list[j];shelf.list[j]=shelf.list[j-1];shelf.list[j-1]=t;}
            m.rule();
            if(read==Kept::Bad)m.add(0,L"Couldn’t read your saved sounds",false);
            for(unsigned i=0;i<shelf.count;++i) {
                Row& r=m.add(CmdSaved+int(i),shelf.list[i].name,true,editor.kept && !_wcsicmp(editor.name,shelf.list[i].name));
                r.more=true;r.draw(shelf.list[i].sound);
            }
            for(unsigned i=1;i<PresetCount;++i){if(presets[i].group!=presets[i-1].group)m.rule();offer(i);}
            const unsigned sounds=m.count;
            m.rule();
            m.add(CmdSave,L"Save\tCtrl+S",!editor.clean() && read!=Kept::Bad);
            m.add(CmdSaveAs,L"Save as…\tCtrl+Shift+S",read!=Kept::Bad);
            m.add(CmdCopy,L"Copy EQ settings\tCtrl+C");
            m.add(CmdPaste,L"Paste EQ settings\tCtrl+V"); // Never greyed out: with nothing to paste, it says so.
            m.pinned=m.count-sounds;
        } else if(id==VolumeField || id==VolumeSlider) {
            m.add(CmdLevel,L"Set back to 0",editor.volume()!=0);
        } else if(id==BoxMenu) {
            DWORD from=0,to=0;
            SendMessageW(box,EM_GETSEL,WPARAM(&from),LPARAM(&to));
            m.add(CmdBoxCut,L"Cut\tCtrl+X",to>from);
            m.add(CmdBoxCopy,L"Copy\tCtrl+C",to>from);
            m.add(CmdBoxPaste,L"Paste\tCtrl+V",IsClipboardFormatAvailable(CF_UNICODETEXT));
            m.rule();
            m.add(CmdBoxAll,L"Select all\tCtrl+A",GetWindowTextLengthW(box)>0);
        } else if(id==WindowMenu) {
            const bool big=IsZoomed(window);
            if(big)m.add(CmdWindow,L"Restore");else m.add(CmdWindow+1,L"Maximise");
            m.add(CmdWindow+2,L"Minimise");
            m.add(CmdWindow+3,L"Move",!big);
            m.add(CmdWindow+4,L"Size",!big);
            m.rule();
            m.add(CmdWindow+5,L"Close\tAlt+F4");
        } else {
            if(menuDot>=0) {
                const Band b=curve.bands[menuDot];
                m.add(CmdRemove,L"Remove dot\tDelete");
                m.add(CmdResetDb,L"Reset loudness\tDouble-click",b.db!=0);
                m.add(CmdResetQ,L"Reset width",b.q!=plainQ(b.kind));
                m.rule();
                m.add(CmdKind+Bell,L"Change just around here\tBell",true,b.kind==Bell);
                m.add(CmdKind+Low,L"Change all the bass\tLow shelf",true,b.kind==Low);
                m.add(CmdKind+High,L"Change all the treble\tHigh shelf",true,b.kind==High);
            } else {
                const bool room_=curve.count<MaxBands;
                if(menuHz){Editor::hertz(menuHz,pitch);swprintf(text,TextMax,L"Add dot at %ls",pitch);}
                else copy(text,L"Add dot\tInsert");
                m.add(CmdAdd,text,room_);
                unsigned flat=0;
                for(unsigned i=0;i<curve.count;++i)flat+=curve.bands[i].db==0;
                m.rule();
                m.add(CmdClear,L"Remove flat dots",flat>0);
            }
            m.rule();
            m.add(CmdUndo,L"Undo\tCtrl+Z",editor.canUndo(false));
            m.add(CmdRedo,L"Redo\tCtrl+Y",editor.canUndo(true));
        }
        m.wide=0;
        for(unsigned i=0;i<m.count;++i) {
            const Row& r=m.rows[i];
            const double in=r.cmd==CmdBack?26:Menu::Indent;
            m.wide=fmax(m.wide,in+wide(r.text,r.ticked || r.cmd==CmdBack?strong:plain)+(r.keys[0]?wide(r.keys,ends)+38:r.drawn?m.aside()+Menu::Shape+22:16)+2*Menu::Edge);
        }
        m.wide=fmin(m.wide,420);
    }
    // Below its button, or where the mouse was.
    void menuFor(int id,const Point* where=nullptr) {
        if(asking || busy() || (locked && id!=WindowMenu) || (id==BoxMenu && !box))return;
        if(id!=BoxMenu)finishBox(true);
        arrange();
        const Item* i=item(id);
        menu.from=where?Box{where->x,where->y,1,1}:i?i->at:Box{14,50,1,1};
        menu.point=where && id!=BoxMenu;
        if(id==BoxMenu) {
            // The box is a window of its own and would cover a menu drawn over it.
            const Item* f=item(editing==NameField?SoundItem:editing);
            if(f){menu.from.y=f->at.y;menu.from.h=f->at.h;}
        }
        build(id);
        showMenu(id);
    }
    void showMenu(int id,int cmd=0) {
        menu.owner=id;
        hover=pressed=None;ghost=false;
        hideTip();
        arrange();
        const int tick=menu.ticked();
        if(keys){if(tick>=0 && menu.rows[tick].enabled)menu.current=tick;else menu.move(1);}
        for(unsigned i=0;cmd && i<menu.count;++i)if(menu.rows[i].cmd==cmd)menu.current=int(i);
        menu.reveal(menu.current>=0?menu.current:tick);
        refresh();
        announce(MenuPanel,true);
        if(menu.current>=0)access(RowItem+menu.current,true);
    }
    void closeMenu() {
        if(!menu.count)return;
        const bool back=menu.owner!=BoxMenu;
        announce(MenuPanel,false);
        menu.clear();
        hover=None;hideTip();
        refresh();
        if(back && keys)access(focus==GraphItem && curve.selected>=0?Dot+curve.selected:focus,true);
    }
    void chooseRow(unsigned i,bool more) {
        if(i>=menu.count || !menu.rows[i].enabled)return;
        const Row r=menu.rows[i];
        if(r.cmd==CmdBack || (more && r.more)) {
            const int was=menu.page;
            build(SoundItem,r.cmd==CmdBack?-1:r.cmd-CmdSaved);
            showMenu(SoundItem,r.cmd==CmdBack?CmdSaved+was:0);
            return;
        }
        closeMenu();
        command(r.cmd);
    }
    void menuKey(WPARAM w) {
        const int was=menu.current;
        switch(w) {
            case VK_ESCAPE:if(menu.page>=0)chooseRow(0,false);else closeMenu();return;
            case VK_TAB:closeMenu();return;
            case VK_LEFT:if(menu.page>=0)chooseRow(0,false);return;
            case VK_RIGHT:if(was>=0 && menu.rows[was].more)chooseRow(unsigned(was),true);return;
            case VK_RETURN:case VK_SPACE:if(was>=0)chooseRow(unsigned(was),false);return;
            case VK_UP:menu.move(-1);break;
            case VK_DOWN:menu.move(1);break;
            case VK_HOME:menu.current=-1;menu.move(1);break;
            case VK_END:menu.current=0;menu.move(-1);break;
            case VK_PRIOR:case VK_NEXT:for(int k=0;k<8;++k) {
                const int at=menu.current;
                menu.move(w==VK_NEXT?1:-1);
                if(at>=0 && (menu.current>at)!=(w==VK_NEXT)){menu.current=at;break;}
            }break;
            default:if((w>='A' && w<='Z') || (w>='0' && w<='9'))menu.letter(wchar_t(w));break;
        }
        menu.reveal(menu.current);
        if(menu.current!=was){refresh();access(RowItem+menu.current,true);}
    }
    // Right-click, the menu key and Shift+F10.
    void context(Point p,bool byKey) {
        arrange();
        if(asking || busy())return;
        keys=byKey;
        if(menu.count) {
            if(byKey)return;
            // A saved sound has a page of its own. Anywhere else, this only closes the menu.
            const int on=under(p);
            if(isRow(on) && menu.rows[on-RowItem].more)chooseRow(unsigned(on-RowItem),true);
            else closeMenu();
            return;
        }
        if(!byKey && p.y<0){p.y=4;menuFor(WindowMenu,&p);return;} // The title bar.
        int id=byKey?focus:under(p);
        menuHz=0;menuDot=-1;
        if(id==GraphItem || id==PitchField || id==LoudField || id==SharpField) {
            menuDot=id==GraphItem && !byKey?curve.hit(p):curve.selected;
            if(menuDot>=0)curve.selected=menuDot;
            else if(curve.area.has(p))menuHz=round(curve.hz(p.x)*10)/10;
            if(!byKey)focus=GraphItem;
            id=GraphItem;
            if(byKey) {
                Item* i=item(menuDot>=0?Dot+menuDot:GraphItem);
                p={i->at.x+i->at.w,i->at.y+i->at.h};
                if(menuDot<0)p={i->at.x+60,i->at.y+40};
            }
            menuFor(id,&p);
        } else if(id==DeviceItem)activate(DeviceItem);
        else if(!byKey && !locked && (id==VolumeField || id==VolumeSlider)){hideTip();if(curve.volume(0))touched();access(VolumeSlider);}
        else if(id==SoundItem || id==VolumeField)menuFor(id);
    }
    // Right-click backs out of whatever is going on, as Escape does. True when there was something.
    bool backOut() {
        hideTip();
        if(asking){answer=0;return true;}
        if(busy()){cancel();return true;}
        if(editing && !menu.count){finishBox(false);return true;}
        return false;
    }

    // ---- questions. A card inside the window, and nothing else works until it is answered.

    // The first paragraph is the question. The button says what it does.
    bool pose(const wchar_t* text,const wchar_t* yes) {
        if(asking)return false;
        const wchar_t* rest=wcsstr(text,L"\n\n");
        copy(askTitle,text);
        if(rest && rest-text<TextMax)askTitle[rest-text]=0;
        copy(askBody,rest?rest+2:L"");
        copy(askYes,yes);
        closeMenu();hideTip();
        if(GetCapture()==window)ReleaseCapture();
        finishBox(true);
        asking=true;leaving=false;answer=-1;askOn=AskYes;hover=pressed=None;ghost=false;
        RECT was={},grown={};
        if(!bare && cardHeight()+16>height && !IsZoomed(window) && !IsIconic(window)) {
            GetWindowRect(window,&was);
            MONITORINFO on={sizeof on,{},{},0};
            GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&on);
            const LONG h=was.bottom-was.top+LONG((cardHeight()+16-height)*scale+1);
            const LONG y=LONG(clamp(was.top,on.rcWork.top,fmax(on.rcWork.top,on.rcWork.bottom-h)));
            SetWindowPos(window,nullptr,was.left,y,was.right-was.left,h,SWP_NOZORDER|SWP_NOACTIVATE);
            GetWindowRect(window,&grown);
        }
        arrange();redraw();
        announce(AskPanel,true);
        access(AskYes,true);
        MSG m;
        while(answer<0) {
            if(GetMessageW(&m,nullptr,0,0)<=0){PostQuitMessage(int(m.wParam));answer=0;break;}
            TranslateMessage(&m);DispatchMessageW(&m);
        }
        asking=false;hover=pressed=None;
        RECT is;
        GetWindowRect(window,&is);
        if(grown.right && EqualRect(&is,&grown))SetWindowPos(window,nullptr,was.left,was.top,was.right-was.left,was.bottom-was.top,SWP_NOZORDER|SWP_NOACTIVATE);
        if(!bare)refresh();
        if(leaving)PostMessageW(window,WM_CLOSE,0,0);
        return answer==1;
    }
    void askKey(WPARAM w) {
        showFocus=true;
        switch(w) {
            case VK_ESCAPE:answer=0;break;
            case VK_RETURN:case VK_SPACE:answer=askOn==AskYes;break;
            case VK_TAB:case VK_LEFT:case VK_RIGHT:case VK_UP:case VK_DOWN:askOn=askOn==AskYes?AskNo:AskYes;access(askOn,true);break;
        }
        redraw();
    }

    // ---- typing a value or a name

    void placeBox() {
        Item* i=item(editing==NameField?SoundItem:editing);
        if(!i || !box)return;
        Box b=i->at;
        if(editing==NameField)b.w=fmax(b.w,fmin(210,item(SideA)->at.x-16-b.x));
        const double edge=editing==VolumeField?3:8;
        const int h=int(18*scale);
        SendMessageW(box,WM_SETFONT,WPARAM(font),FALSE);
        SetWindowPos(box,HWND_TOP,int((b.x+edge)*scale),int((b.y+b.h/2)*scale)-h/2,int((b.w-2*edge)*scale),h,SWP_SHOWWINDOW);
    }
    void openBox(int id,const wchar_t* rename=nullptr) {
        if(locked || asking || busy())return;
        closeMenu();
        finishBox(true);
        copy(renaming,rename);
        arrange();
        if(id!=NameField && !item(id))return;
        wchar_t text[NameMax]=L"";
        const int s=curve.selected;
        switch(id) {
            case PitchField:swprintf(text,NameMax,L"%.10g",round(curve.bands[s].hz*100)/100);break;
            case LoudField:swprintf(text,NameMax,L"%.10g",round(curve.bands[s].db*100)/100);break;
            case SharpField:swprintf(text,NameMax,L"%.10g",round(curve.bands[s].q*1000)/1000);break;
            case VolumeField:swprintf(text,NameMax,L"%.1f",editor.volume());break;
            case NameField:
                if(renaming[0] || editor.kept)copy(text,renaming[0]?renaming:editor.name);
                editor.say(renaming[0]?L"Type the new name and press Enter. Esc cancels.":L"Type a name and press Enter. Esc cancels.");
                break;
        }
        box=CreateWindowExW(0,L"EDIT",text,WS_CHILD|ES_AUTOHSCROLL|(id==NameField?ES_LEFT:ES_CENTER),0,0,10,10,window,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!box)return;
        editing=id;fieldDot=s;
        focus=id==NameField?SoundItem:id;
        SetWindowLongPtrW(box,GWLP_USERDATA,LONG_PTR(this));
        boxWas=(WNDPROC)SetWindowLongPtrW(box,GWLP_WNDPROC,LONG_PTR(boxProc));
        SendMessageW(box,EM_LIMITTEXT,id==NameField?36:24,0);
        placeBox();
        SendMessageW(box,EM_SETSEL,0,-1);
        hideTip();
        SetFocus(box);
        refresh();
    }
    // "1,000", "1k", "-3 dB" and "−3,5" all mean what they look like.
    static bool parse(const wchar_t* s,double& v) {
        wchar_t clean[64],point[4]=L".";
        unsigned n=0;
        GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT,LOCALE_SDECIMAL,point,4);
        for(;*s && n<60;++s) {
            if(*s==L' ' || *s==0xA0 || *s==0x202F)continue;
            if(*s==L','){if(point[0]==L',')clean[n++]=L'.';else if(!iswdigit(s[1]) || !iswdigit(s[2]) || !iswdigit(s[3]) || iswdigit(s[4]))return false;continue;}
            clean[n++]=*s==0x2212?L'-':wchar_t(towlower(*s));
        }
        clean[n]=0;
        wchar_t* end;
        const wchar_t* from=clean;
        if(*from==L'q')++from;
        if(!*from || !wcschr(L"+-.0123456789",*from) || wcschr(from,L'x'))return false;
        v=wcstod(from,&end);
        if(end==from)return false;
        if(*end==L'k'){v*=1000;++end;}
        return isfinite(v) && (!*end || !wcscmp(end,L"hz") || !wcscmp(end,L"db") || !wcscmp(end,L"q"));
    }
    bool set(int id,const wchar_t* text) {
        double v=0;
        const bool number=parse(text,v);
        if(id==VolumeField) {
            if(!number || !(v>=-24 && v<=MostVolume)){editor.say(L"Volume goes from −24 to +12 dB.");return false;}
            curve.volume(v);
        } else {
            if(curve.selected<0)return false;
            Band b=curve.bands[curve.selected];
            (id==PitchField?b.hz:id==LoudField?b.db:b.q)=v;
            if(!number || !same(b,clamp(b))) {
                editor.say(id==PitchField?L"Pitch goes from 20 to 20,000 Hz.":id==LoudField?L"Loudness goes from −12 to +12 dB.":L"Width (Q) goes from 0.25 to 10.");
                return false;
            }
            curve.replace(b);
        }
        touched();
        return true;
    }
    void finishBox(bool keep,bool ask_=false) {
        if(!editing)return;
        if(menu.owner==BoxMenu)closeMenu();
        const int id=editing;
        wchar_t text[NameMax],was[NameMax];
        copy(was,renaming);renaming[0]=0;
        GetWindowTextW(box,text,NameMax);
        const bool edited=SendMessageW(box,EM_GETMODIFY,0,0);
        editing=None; // First, because destroying the box sends a focus message back here.
        HWND old=box;
        box=nullptr;
        if(GetFocus()==old)SetFocus(window);
        DestroyWindow(old);
        if(id==NameField) {
            size_t a=wcsspn(text,L" \t"),n=wcslen(text);
            while(n>a && (text[n-1]==L' ' || text[n-1]==L'\t'))text[--n]=0;
            editor.say(L"");
            if(was[0]) {
                if(keep && ask_ && text[a] && wcscmp(was,text+a) && !editor.rename(was,text+a)) {
                    wchar_t taken[TextMax];
                    swprintf(taken,TextMax,L"You already have a sound called “%ls”.",text+a);
                    editor.say(taken);
                }
            } else if(keep && ask_ && text[a] && !editor.saveAs(text+a,false)) {
                wchar_t question[TextMax];
                swprintf(question,TextMax,L"You already have a sound called “%ls”. Replace it?",text+a);
                if(ask(*this,question,L"Replace"))editor.saveAs(text+a,true);
            }
            access(SoundItem);
        } else if(keep && edited && (id==VolumeField || curve.selected==fieldDot))set(id,text);
        refresh();
    }
    // Scrolling over a value, or the arrow keys on it.
    void adjust(int id,int direction,bool fine) {
        if(id==VolumeField || id==VolumeSlider)curve.volume(clamp(editor.volume()+direction*(fine?.1:.5),-24,MostVolume));
        else if(curve.selected>=0) {
            Band b=curve.bands[curve.selected];
            const double by=direction*(fine?.1:1);
            if(id==PitchField)b.hz*=pow(2,by/12);else if(id==LoudField)b.db=round((b.db+by*.5)*100)/100;else b.q=round((b.q+by*.1)*1000)/1000;
            curve.replace(clamp(b));
        }
        touched(true);
        access(id);
    }
    // The graph comes along at every step of the pointer, even between two volumes.
    void slide(Point p,bool precise) {
        if(curve.slide(p.y,precise)){touched();access(VolumeSlider);}else redraw();
    }
    static LRESULT CALLBACK boxProc(HWND h,UINT message,WPARAM w,LPARAM l) {
        App* a=(App*)GetWindowLongPtrW(h,GWLP_USERDATA);
        const WNDPROC was=a->boxWas;
        switch(message) {
            case WM_CONTEXTMENU: {
                const bool byKey=l==-1;
                POINT s={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
                if(byKey){s={0,0};ClientToScreen(h,&s);}
                ScreenToClient(a->window,&s);
                const Point p={s.x/a->scale,s.y/a->scale};
                a->keys=byKey;
                a->closeMenu();
                a->menuFor(BoxMenu,&p);
                return 0;
            }
            case WM_LBUTTONDOWN:a->closeMenu();break;
            case WM_RBUTTONDOWN:if(a->menu.count || a->editing!=NameField)return 0;break;
            case WM_RBUTTONUP:
                // A number goes back to what it was. A name keeps its menu, to paste with.
                if(a->menu.count){a->closeMenu();return 0;}
                if(a->editing!=NameField){a->finishBox(false);return 0;}
                break;
            case WM_KEYDOWN:
                a->keys=true;
                a->eatLetter=a->menu.count;
                if(a->menu.count){a->menuKey(w);return 0;}
                if(w=='A' && held(VK_CONTROL)){SendMessageW(h,EM_SETSEL,0,-1);a->eatLetter=true;return 0;}
                if(w==VK_RETURN || w==VK_ESCAPE){a->showFocus=true;a->finishBox(w==VK_RETURN,true);return 0;}
                if(w==VK_TAB){a->showFocus=true;a->finishBox(true);a->step(held(VK_SHIFT));return 0;}
                if((w==VK_UP || w==VK_DOWN) && a->editing!=NameField) {
                    const int id=a->editing;
                    a->finishBox(true);a->adjust(id,w==VK_UP?1:-1,held(VK_SHIFT));a->openBox(id);
                    return 0;
                }
                break;
            case WM_CHAR:if(a->eatLetter || w==VK_RETURN || w==VK_ESCAPE || w==VK_TAB)return 0;break;
            case WM_MOUSEWHEEL:return 0;
            case WM_KILLFOCUS: {
                const LRESULT r=CallWindowProcW(was,h,message,w,l);
                if(a->box==h)a->finishBox(true);
                return r;
            }
        }
        return CallWindowProcW(was,h,message,w,l);
    }

    // ---- slow work, away from the window

    void choose(const Device& d) {
        if(job)return;
        if(!pc->on(d.id)){start(Job::SetUp,&d);return;}
        // Picking a device means "use this one". The EQ and the sound both go there.
        if(!editor.show(d.id)) {
            wchar_t text[TextMax];
            swprintf(text,TextMax,L"Couldn’t open %ls. Check that it’s connected.",d.name);
            editor.say(text);refresh();
            return;
        }
        told();
        editor.picked(d.id,false);
        pulse();access(DeviceItem);refresh();
        start(Job::Play,&d);
    }
    void start(Job::Kind kind_,const Device* d=nullptr) {
        if(job || locked)return;
        finishBox(true);
        Job* j=(Job*)calloc(1,sizeof(Job));
        if(!j)return;
        j->kind=kind_;j->app=this;
        if(d)j->device=*d;
        job=j;
        if(kind_==Job::Restore){editor.saveDraft();told();locked=true;editor.say(L"Putting the original sound back…");}
        if(kind_==Job::SetUp)editor.say(L"Checking this device…");
        if(kind_==Job::Update)editor.say(L"Checking for updates…");
        refresh();
        HANDLE t=CreateThread(nullptr,0,work,j,0,nullptr);
        if(t)CloseHandle(t);else {job=nullptr;locked=false;free(j);}
    }
    // The installer opens the window this way. Offer the one step that still needs the person.
    void welcome() {
        if(!editor.id[0] || (editor.linked && !pc->stale() && pc->accepts()))return;
        Device d;
        copy(d.id,editor.id);copy(d.name,editor.device);
        start(Job::SetUp,&d);
    }
    static DWORD WINAPI work(void* p) {
        Job& j=*(Job*)p;
        System& pc=*j.app->pc;
        HWND window=j.app->window;
        const bool com=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
        switch(j.kind) {
            case Job::List:j.ok=pc.list(j.found);break;
            case Job::Play:j.playing=pc.play(j.device.id);break;
            case Job::Restore:j.code=pc.restore();break;
            case Job::Update:j.ok=pc.newest(j.newest);break;
            case Job::SetUp:
                j.update=pc.on(j.device.id);
                j.allow=!pc.accepts();
                j.fix=j.update && j.allow && !pc.stale();
                if((!j.update && pc.refusal(j.device.id,j.why)) || !SendMessageW(window,WM_JOBASK,0,LPARAM(&j)))break;
                j.ok=pc.add(j.device.id,j.allow);
                if(j.update)j.code=pc.stale() || !pc.accepts();
                // Trust where Windows says Phase is, not what the setup reported.
                j.ready=pc.on(j.device.id);
                // Windows audio has just restarted. Bluetooth can need a few seconds.
                for(int i=0;j.ready && i<40;++i) {
                    BYTE data[BytesMax];
                    unsigned size;
                    if(pc.read(j.device.id,data,size)){j.playing=j.update || pc.play(j.device.id);break;}
                    Sleep(250);
                }
                break;
        }
        if(com)CoUninitialize();
        if(!PostMessageW(window,WM_JOBDONE,0,LPARAM(&j)))free(&j);
        return 0;
    }
    bool confirmSetUp(const Job& j) {
        wchar_t text[1200];
        if(j.fix)copy(text,L"Let Windows load Phase again?\n\nA Windows setting that Phase needs is off. Removing another EQ can do that. "
            L"Sound will stop for a moment and Windows will ask for permission. Your sounds are kept.");
        else if(j.update)copy(text,L"Update Phase’s sound engine?\n\nSound will stop for a moment and Windows will ask for permission. Your sounds are kept.");
        else swprintf(text,1200,L"Set up Phase on %ls and your other devices?\n\nSound will stop for a moment and Windows will ask for permission. "
            L"This is needed once. After that, switching is one click.",j.device.name);
        if(j.allow)wcscat(text,L"\n\nThis also changes a Windows safety setting. Windows normally blocks sound effects without a paid certificate, "
            L"and Phase EQ is free, so it doesn’t have one. Windows will then allow them from any app on this PC, not only Phase.\n\n"
            L"Removing Phase changes the setting back, unless another app needs it.");
        if(!ask(*this,text,j.fix?L"Allow":j.allow?(j.update?L"Allow and update":L"Allow and set up"):j.update?L"Update":L"Set up"))return false;
        editor.saveDraft();
        told();
        locked=true;
        editor.say(j.fix?L"Turning the Windows setting back on…":j.update?L"Updating the sound engine…":L"Setting up your devices…");
        refresh();
        return true;
    }
    void done(Job& j) {
        wchar_t text[TextMax]=L"";
        const bool went=locked;
        job=nullptr;locked=false;
        switch(j.kind) {
            case Job::List:
                devices=j.found;editor.sift(devices);
                if(!j.ok){editor.say(L"Couldn’t get the list from Windows. Try again.");break;}
                refresh();
                menuFor(DeviceItem);
                return;
            case Job::Play:
                editor.picked(j.device.id,j.playing);
                swprintf(text,TextMax,j.playing?editor.returned?L"Now playing on %ls, with the sound it had before.":L"Now playing on %ls.":L"EQ is on %ls. Pick it in Windows to hear it.",j.device.name);
                break;
            case Job::Update: {
                static const unsigned numbers[]={PHASE_NUMBERS};
                Version mine;
                for(int i=0;i<3;++i)mine.part[i]=numbers[i];
                const unsigned* v=j.newest.part;
                if(!j.ok)copy(text,L"Couldn’t check for updates. Are you online?");
                else if(!j.newest.above(mine))copy(text,L"You have the newest version.");
                else swprintf(text,TextMax,pc->visit()?L"Phase EQ %u.%u.%u is out. The download page is open in your browser.":
                    L"Phase EQ %u.%u.%u is out. Find it on the Phase EQ page on GitHub.",v[0],v[1],v[2]);
                break;
            }
            case Job::Restore:
                editor.open(nullptr);
                copy(text,j.code==0?L"Original sound restored.":j.code==1?L"Nothing changed.":L"Couldn’t finish. Try removing Phase again.");
                break;
            case Job::SetUp:
                if(j.why[0])swprintf(text,TextMax,L"Can’t use Phase on %ls. %ls",j.device.name,j.why);
                else if(!went || (!j.ok && (j.update || !j.ready)))copy(text,L"Nothing changed.");
                else if(j.update) {
                    editor.show(j.device.id);
                    if(j.fix)copy(text,j.code?L"Couldn’t turn the Windows setting back on.":L"Fixed. Windows can load Phase again.");
                    else copy(text,j.code?L"Couldn’t update the sound engine.":L"The sound engine is up to date.");
                }
                else if(!j.ready)swprintf(text,TextMax,L"Setup failed. %ls is unchanged.",j.device.name);
                else if(!editor.show(j.device.id))swprintf(text,TextMax,L"%ls is set up. It will show here once it reconnects.",j.device.name);
                else {
                    editor.picked(j.device.id,j.playing);
                    swprintf(text,TextMax,j.playing?editor.returned?L"Now playing on %ls, with the sound it had before.":L"Now playing on %ls.":L"EQ is on %ls. Pick it in Windows to hear it.",j.device.name);
                }
                break;
        }
        if(text[0])editor.say(text);
        if(j.kind==Job::SetUp || j.kind==Job::Play)editor.returned=false; // Said once.
        access(DeviceItem);access(PowerItem);refresh();
    }

    // ---- tooltips

    void hideTip() {
        KillTimer(window,TipTimer);
        if(!tipShown)return;
        tipShown=false;tipGone=GetTickCount64();
        redraw();
    }
    void showHelp(){hideTip();tipFor=HelpItem;tipShown=true;redraw();}
    void tip() {
        int want=inside && !busy() && !editing?hover:None;
        if(want==GraphItem){const int d=curve.hit(mouse);want=d>=0?Dot+d:None;}
        if(want==tipFor)return;
        hideTip();
        tipFor=want;
        // Moving along from one to the next, the rest come at once.
        const Item* i=item(want);
        if(want && i && i->tip[0])SetTimer(window,TipTimer,GetTickCount64()-tipGone<400?60:500,nullptr);
    }

    // ---- mouse and keyboard

    Point at(LPARAM l) const {return {GET_X_LPARAM(l)/scale,GET_Y_LPARAM(l)/scale};}
    void cursor(Point p) {
        const int id=curve.dragging?int(GraphItem):curve.sliding?int(VolumeSlider):under(p);
        const Item* i=item(id);
        const wchar_t* shape=IDC_ARROW;
        if(onTop(id))shape=i->enabled && (isRow(id) || id==AskNo || id==AskYes)?IDC_HAND:IDC_ARROW;
        else if(locked)shape=IDC_WAIT;
        else if(curve.sliding)shape=IDC_SIZENS;
        else if(curve.dragging)shape=IDC_SIZEALL;
        else if(curve.pulling || ghost)shape=IDC_SIZENS;
        else if(id==GraphItem)shape=curve.hit(p)>=0?IDC_HAND:IDC_ARROW;
        else if(i && i->enabled && id!=StatusItem)shape=IDC_HAND;
        SetCursor(LoadCursorW(nullptr,shape));
    }
    void moved(Point p,bool precise) {
        // Windows also sends this when nothing moved, for example after a key.
        const bool still=p.x==mouse.x && p.y==mouse.y;
        mouse=p;
        if(!inside) {
            inside=true;
            TRACKMOUSEEVENT t={sizeof t,TME_LEAVE,window,0};
            TrackMouseEvent(&t);
        }
        const int was=hover;
        if(asking || menu.count) {
            hover=under(p);
            const int row=isRow(hover) && menu.rows[hover-RowItem].enabled?hover-RowItem:-1;
            if(menu.count && !still && row!=menu.current){menu.current=row;redraw();}
            if(was!=hover)redraw();
            cursor(p);tip();
            return;
        }
        const bool ghostWas=ghost,wasPulling=curve.pulling;
        if(curve.sliding)slide(p,precise);
        if(curve.drag(p,precise)){if(wasPulling)pulse();touched();}
        hover=curve.sliding?int(VolumeSlider):curve.dragging || curve.pulling?int(GraphItem):under(p);
        ghost=!locked && !curve.dragging && (curve.pulling || (hover==GraphItem && !pressed && curve.onLine(p)));
        if(was!=hover || ghost!=ghostWas || hover==GraphItem)redraw();
        cursor(p);tip();
    }
    void pressAt(Point p,bool twice,bool precise) {
        keys=false;
        hideTip();
        mouse=p;
        if(asking || menu.count) {
            arrange();
            const int on=under(p),owner=menu.owner;
            if(isRow(on) || ((on==AskNo || on==AskYes) && !twice)){pressed=on;SetCapture(window);redraw();}
            if(asking || on)return;
            // A click outside only closes the menu, unless it opens the other one.
            closeMenu();
            const int next=under(p);
            if((next!=DeviceItem && next!=SoundItem) || next==owner)return;
        }
        finishBox(true);
        arrange();
        showFocus=false;
        const int id=under(p);
        if(locked)return;
        if(id==VolumeSlider) {
            const Box t=track();
            focus=VolumeField;
            if(p.y<=t.y+t.h+9) {
                curve.hold(p.y,precise);
                SetCapture(window);
                slide(p,precise);
            }
            cursor(p);redraw();
            return;
        }
        if(id==GraphItem) {
            focus=GraphItem;
            const bool began=curve.press(p,twice,precise);
            if(began)SetCapture(window);
            ghost=curve.pulling;
            touched();
            access(curve.selected>=0?Dot+curve.selected:GraphItem,true);
        } else if(id){pressed=id;SetCapture(window);redraw();}
        cursor(p);
    }
    void letGo(const Point* p) {
        if(busy()) {
            curve.release();editor.dragEnded();
            tell();
            ghost=false;
            if(GetCapture()==window)ReleaseCapture();
            refresh();
        }
        const int id=pressed;
        pressed=None;
        if(id) {
            if(GetCapture()==window)ReleaseCapture();
            redraw();
            if(p && under(*p)==id) {
                const Item* i=item(id);
                if(i && i->focusable)focus=id;
                // The dots at the end of a saved sound open its own page.
                if(i && isRow(id))chooseRow(unsigned(id-RowItem),p->x>i->at.x+i->at.w-Menu::More);
                else activate(id);
            }
        }
    }
    void cancel() {
        curve.cancel();editor.dragCancelled();
        tell();
        ghost=false;
        if(GetCapture()==window)ReleaseCapture();
        refresh();
    }
    bool key(WPARAM w) {
        const bool ctrl=held(VK_CONTROL),shift=held(VK_SHIFT),listed=tipShown && tipFor==HelpItem;
        keys=true;
        hideTip();
        if(asking){askKey(w);return true;}
        if(menu.count){menuKey(w);return true;}
        if(w==VK_F1){if(!listed && !busy())showHelp();return true;}
        if(listed && w==VK_ESCAPE)return true;
        if(w==VK_ESCAPE) {
            if(busy())cancel();else PostMessageW(window,WM_CLOSE,0,0);
            return true;
        }
        if(locked || busy())return false;
        if(ctrl)switch(w) {
            case '1':case VK_NUMPAD1:activate(SideA);return true;
            case '2':case VK_NUMPAD2:activate(SideB);return true;
            case 'S':command(shift?CmdSaveAs:CmdSave);return true;
            case 'O':activate(SoundItem);return true;
            case 'C':command(CmdCopy);return true;
            case 'V':command(CmdPaste);return true;
            case 'Z':command(shift?CmdRedo:CmdUndo);return true;
            case 'Y':command(CmdRedo);return true;
            default:return false;
        }
        if(w==VK_TAB){showFocus=true;step(shift);return true;}
        if(w=='B'){activate(PowerItem);return true;}
        const int up=(w==VK_UP)-(w==VK_DOWN),right=(w==VK_RIGHT)-(w==VK_LEFT);
        // After a click on a button, the arrows still belong to the graph. Tab is how they leave it.
        const bool number=focus>=PitchField && focus<=VolumeField;
        if((up || right) && !showFocus && !number)focus=GraphItem;
        if(focus!=GraphItem) {
            if(w==VK_RETURN || w==VK_SPACE){showFocus=true;activate(focus);return true;}
            if((up || right) && number){showFocus=true;adjust(focus,up?up:right,shift);return true;}
            if(right && (focus==SideA || focus==SideB)){showFocus=true;focus=right>0?SideB:SideA;activate(focus);access(focus,true);return true;}
            if(up<0 && (focus==DeviceItem || focus==SoundItem)){activate(focus);return true;}
            return false;
        }
        // The arrows move the dot the way they point, as the mouse does.
        if(up || right) {
            showFocus=true;
            if(curve.nudge(right,up,shift))touched(true);
            redraw();
            return true;
        }
        const int n=int(curve.count);
        switch(w) {
            case VK_PRIOR:case VK_NEXT: {
                const int way=w==VK_NEXT?1:-1,next=curve.beside(way);
                showFocus=true;pick(next<0?curve.beside(-way,true):next);
                return true;
            }
            case VK_HOME:case VK_END:showFocus=true;pick(curve.beside(w==VK_END?1:-1,true));return true;
            case VK_DELETE:editor.removeDot(curve.selected);touched();return true;
            case VK_INSERT:menuHz=0;showFocus=true;command(CmdAdd);if(curve.selected>=0)access(Dot+curve.selected,true);return true;
            case VK_RETURN:case VK_SPACE:if(n)openBox(LoudField);return true;
        }
        return false;
    }
    void look() {
        paint_.read();
        if(field)DeleteObject(field);
        field=CreateSolidBrush(gdi(paint_.base));
        lose();
        const BOOL dark=!paint_.contrast;
        const COLORREF title=paint_.contrast?0xFFFFFFFF:gdi(paint_.back);
        DwmSetWindowAttribute(window,20,&dark,sizeof dark);
        DwmSetWindowAttribute(window,35,&title,sizeof title);
        const int corners=3; // Windows 11's smaller window corners, to match the ones inside.
        DwmSetWindowAttribute(window,33,&corners,sizeof corners);
        redraw();
    }
    LRESULT handle(UINT message,WPARAM w,LPARAM l) {
        switch(message) {
            case WM_SIZE:closeMenu();measure();return 0;
            case WM_NCLBUTTONDOWN:closeMenu();break;
            case WM_DPICHANGED: {
                const RECT* r=(const RECT*)l;
                SetWindowPos(window,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
                measure();
                return 0;
            }
            case WM_GETMINMAXINFO: {
                if(bare)break;
                RECT r={0,0,MulDiv(MinWidth,GetDpiForWindow(window),96),MulDiv(MinHeight,GetDpiForWindow(window),96)};
                AdjustWindowRectExForDpi(&r,WS_OVERLAPPEDWINDOW,FALSE,0,GetDpiForWindow(window));
                ((MINMAXINFO*)l)->ptMinTrackSize={r.right-r.left,r.bottom-r.top};
                return 0;
            }
            case WM_ERASEBKGND:return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps;BeginPaint(window,&ps);
                const HRESULT hr=paint();
                EndPaint(window,&ps);
                if(hr==D2DERR_RECREATE_TARGET)redraw();
                due();animate();
                return 0;
            }
            case WM_TIMER:
                if(w==ApplyTimer){told();editor.apply();refresh();}
                else if(w==WatchTimer) {
                    // Windows can take 100 ms to answer. Ask when nothing on screen is moving.
                    if(busy() || pulseAt || pc->ticks()-movedAt<150)return 0;
                    const bool quiet=!job && !editing && !menu.count && !asking && !pressed && !busy() && !locked;
                    wchar_t was[IdMax];
                    copy(was,editor.id);
                    if(!locked && editor.tick(quiet)){if(wcscmp(was,editor.id)){pulse();access(DeviceItem);}refresh();}
                }
                else if(w==TipTimer){KillTimer(window,TipTimer);tipShown=item(tipFor)!=nullptr;redraw();}
                else if(w==WidthTimer){KillTimer(window,WidthTimer);widthShown=false;redraw();}
                else if(w==NoticeTimer){KillTimer(window,NoticeTimer);if(!job && editing!=NameField){editor.say(L"");refresh();}}
                return 0;
            case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:pressAt(at(l),message==WM_LBUTTONDBLCLK,w&MK_SHIFT);return 0;
            case WM_MOUSEMOVE:
                due();
                movedAt=pc?pc->ticks():0;
                moved(at(l),w&MK_SHIFT);
                return 0;
            case WM_LBUTTONUP: {
                // A quick flick can arrive as a press and a release with no move between.
                const Point p=at(l);
                if(busy())moved(p,w&MK_SHIFT);
                letGo(&p);
                cursor(p);
                return 0;
            }
            case WM_RBUTTONDOWN:eatRight=backOut();if(eatRight)return 0;break;
            case WM_NCRBUTTONDOWN:eatRight=false;break;
            case WM_CAPTURECHANGED:if(HWND(l)!=window)letGo(nullptr);return 0;
            case WM_MOUSELEAVE:inside=ghost=false;hover=None;if(!keys)menu.current=-1;tip();redraw();return 0;
            case WM_SETCURSOR:if(LOWORD(l)==HTCLIENT && HWND(w)==window)return TRUE;break; // Set on each move.
            case WM_MOUSEWHEEL: {
                POINT s={GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(window,&s);
                const Point p={s.x/scale,s.y/scale};
                const double notches=GET_WHEEL_DELTA_WPARAM(w)/double(WHEEL_DELTA);
                const int id=under(p);
                if(menu.count && !asking) {
                    if(onTop(id)){hideTip();menu.scroll-=notches*2*Menu::High;arrange();mouse={-1,-1};moved(p,false);redraw();}
                    return 0;
                }
                if(locked || editing || asking || busy())return 0;
                if(id==GraphItem){if(curve.wheel(p,notches,w&MK_SHIFT))touched(true);showWidth();}
                else if(id>=PitchField && id<=VolumeSlider) {
                    // Touchpads send many small steps. Wait for a whole one.
                    wheelLeft+=notches;
                    const int whole=int(wheelLeft);
                    if(whole){wheelLeft-=whole;adjust(id,whole>0?1:-1,w&MK_SHIFT);}
                }
                return 0;
            }
            case WM_CONTEXTMENU: {
                if(HWND(w)!=window)break;
                if(eatRight && l!=-1){eatRight=false;return 0;}
                POINT s={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
                ScreenToClient(window,&s);
                context({s.x/scale,s.y/scale},l==-1);
                return 0;
            }
            case WM_KEYDOWN:
                if(asking && l&1<<30)return 0; // Still held from before. That answers nothing.
                if(key(w))return 0;
                break;
            // As typed, so they work wherever a keyboard keeps them. With Shift they are { and }.
            case WM_CHAR:if(w=='[' || w==']' || w=='{' || w=='}'){widen(w==']' || w=='}'?1:-1,w=='{' || w=='}');return 0;}break;
            case WM_SYSCOMMAND:
                // Alt does nothing by itself. Windows would open the window menu and take the arrow keys with it.
                if((w&0xFFF0)==SC_KEYMENU && !l)return 0;
                // Alt+Space, and a click on the icon in the title bar.
                if((w&0xFFF0)==SC_MOUSEMENU || (w&0xFFF0)==SC_KEYMENU) {
                    const Point p={8,4};
                    if(asking)return 0;
                    keys=(w&0xFFF0)==SC_KEYMENU;
                    closeMenu();
                    menuFor(WindowMenu,&p);
                    return 0;
                }
                break;
            case WM_SETFOCUS:case WM_KILLFOCUS:redraw();return 0;
            case WM_ACTIVATE:if(!LOWORD(w)){closeMenu();hideTip();}if(LOWORD(w) && !asking && pc && !job && !editing && editor.refresh())refresh();break;
            case WM_CTLCOLOREDIT:
                SetTextColor(HDC(w),gdi(paint_.ink));SetBkColor(HDC(w),gdi(paint_.base));
                return LRESULT(field);
            case WM_SETTINGCHANGE:case WM_SYSCOLORCHANGE:case WM_THEMECHANGED:look();break;
            case WM_GETOBJECT:if(LRESULT r=object(w,l))return r;break;
            case WM_ACTIVATEITEM:keys=true;activate(int(w));return 0;
            case WM_JOBASK:return confirmSetUp(*(Job*)l);
            case WM_JOBDONE:done(*(Job*)l);free((void*)l);return 0;
            case WM_ENDSESSION:if(w){editor.saveDraft();keepPlace();}return 0;
            case WM_CLOSE:
                if(asking){answer=0;leaving=!bare;return 0;}
                finishBox(true);
                if(!locked)editor.saveDraft();
                keepPlace();
                DestroyWindow(window);
                return 0;
            case WM_DESTROY:object(0,0);lose();if(!bare)PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(window,message,w,l);
    }
    LRESULT object(WPARAM w,LPARAM l); // See access.h.
    static LRESULT CALLBACK receive(HWND window,UINT message,WPARAM w,LPARAM l) {
        auto* app=(App*)GetWindowLongPtrW(window,GWLP_USERDATA);
        if(message==WM_NCCREATE) {
            app=(App*)((CREATESTRUCTW*)l)->lpCreateParams;
            app->window=window;
            SetWindowLongPtrW(window,GWLP_USERDATA,(LONG_PTR)app);
        }
        return app?app->handle(message,w,l):DefWindowProcW(window,message,w,l);
    }
    // A shortcut set to open minimized still does.
    int showAs(int show) const {return full && show!=SW_SHOWMINIMIZED && show!=SW_SHOWMINNOACTIVE && show!=SW_MINIMIZE?SW_SHOWMAXIMIZED:show;}
    // For next time. A question makes the window taller for a while, so that size isn't kept.
    void keepPlace() {
        if(bare || asking)return;
        WINDOWPLACEMENT at;at.length=sizeof at;
        RECT r;
        if(!GetWindowPlacement(window,&at) || !GetWindowRect(window,&r))return;
        Place p;
        p.full=IsZoomed(window) || (IsIconic(window) && (at.flags&WPF_RESTORETOMAXIMIZED));
        if(p.full || IsIconic(window)) {
            // The size it goes back to. Windows counts this one from the taskbar's edge.
            r=at.rcNormalPosition;
            MONITORINFO on={sizeof on,{},{},0};
            if(GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST),&on))
                OffsetRect(&r,on.rcWork.left-on.rcMonitor.left,on.rcWork.top-on.rcMonitor.top);
        }
        p.left=r.left;p.top=r.top;p.width=r.right-r.left;p.height=r.bottom-r.top;p.dpi=int(GetDpiForWindow(window));
        editor.library.rememberPlace(p);
    }
    // Back where it was, but always whole on a screen that is there now.
    void putBack(const Place& p,const RECT& work) {
        const int dpi=int(GetDpiForWindow(window));
        // Windows' borders are partly invisible, and a window at a screen's edge hangs over by that much.
        const int over=GetSystemMetricsForDpi(SM_CXSIZEFRAME,dpi)+GetSystemMetricsForDpi(SM_CXPADDEDBORDER,dpi);
        const int left=work.left-over,right=work.right+over,top=work.top,bottom=work.bottom+over;
        int w=MulDiv(p.width,dpi,p.dpi),h=MulDiv(p.height,dpi,p.dpi);
        if(w>right-left)w=right-left;
        if(h>bottom-top)h=bottom-top;
        const int x=p.left>right-w?right-w:p.left<left?left:p.left,y=p.top>bottom-h?bottom-h:p.top<top?top:p.top;
        SetWindowPos(window,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
    }
    bool create(const wchar_t* class_,DWORD style,int x=CW_USEDEFAULT,int y=CW_USEDEFAULT) {
        const HINSTANCE self=GetModuleHandleW(nullptr);
        paint_.read();
        WNDCLASSEXW c={};
        c.cbSize=sizeof c;c.style=CS_DBLCLKS;c.lpfnWndProc=receive;c.hInstance=self;
        c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hIcon=LoadIconW(self,MAKEINTRESOURCEW(1));
        c.hbrBackground=CreateSolidBrush(gdi(paint_.back));c.lpszClassName=class_;
        if(!RegisterClassExW(&c) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
        if(!CreateWindowExW(0,class_,L"Phase EQ",style,x,y,100,100,nullptr,nullptr,self,this))return false;
        look();
        return true;
    }
    // The uninstaller's question, in a small window of its own. False when it can't be shown.
    bool alone(const wchar_t* text,const wchar_t* yes,bool& said) {
        bare=true;
        if(!create(L"PhaseEQQuestion",WS_CAPTION|WS_SYSMENU))return false;
        const UINT dpi=GetDpiForWindow(window);
        const wchar_t* rest=wcsstr(text,L"\n\n");
        copy(askTitle,text);
        if(rest && rest-text<TextMax)askTitle[rest-text]=0;
        copy(askBody,rest?rest+2:L"");
        width=470;
        RECT r={0,0,MulDiv(470,dpi,96),LONG(cardHeight()*dpi/96+.5)};
        AdjustWindowRectExForDpi(&r,WS_CAPTION|WS_SYSMENU,FALSE,0,dpi);
        MONITORINFO on={sizeof on,{},{},0};
        GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTOPRIMARY),&on);
        const LONG w=r.right-r.left,h=r.bottom-r.top;
        SetWindowPos(window,nullptr,(on.rcWork.left+on.rcWork.right-w)/2,(on.rcWork.top+on.rcWork.bottom-h)/2,w,h,SWP_NOZORDER);
        ShowWindow(window,SW_SHOW);
        SetForegroundWindow(window);
        said=pose(text,yes);
        DestroyWindow(window);
        return true;
    }
    bool open(System& system,const wchar_t* folder=nullptr,int w=820,int h=560) {
        pc=&system;
        if(!editor.begin(system,folder))editor.say(L"Couldn’t open your Phase folder, so nothing will be saved.");
        arrange();
        const DWORD style=WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN;
        Place p;
        MONITORINFO on={sizeof on,{},{},0};
        full=false;
        // The window learns its monitor's display scale when it's made, so make it there and size it after.
        if(editor.library.place(p)) {
            const RECT r={p.left,p.top,p.left+p.width,p.top+p.height};
            if(!GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST),&on))p.width=0;
        }
        if(p.width) {
            if(!create(L"PhaseEQNative",style,on.rcWork.left,on.rcWork.top))return false;
            putBack(p,on.rcWork);
            full=p.full;
        } else {
            if(!create(L"PhaseEQNative",style))return false;
            const UINT dpi=GetDpiForWindow(window);
            SetWindowPos(window,nullptr,0,0,MulDiv(w,dpi,96),MulDiv(h,dpi,96),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        }
        SetTimer(window,WatchTimer,500,nullptr); // See WM_TIMER for when it looks.
        return true;
    }
};
bool askPerson(App& app,const wchar_t* text,const wchar_t* yes){return app.pose(text,yes);}
// For the uninstaller, which has no window to ask in. Windows' own box is only the last resort.
bool question(const wchar_t* text,const wchar_t* yes) {
    static App app;
    bool said=false;
    if(SUCCEEDED(openGraphics()) && app.alone(text,yes,said))return said;
    return MessageBoxW(nullptr,text,L"Phase EQ",MB_OKCANCEL)==IDOK;
}
// The uninstaller runs this first, then checks for itself that the engine is gone.
[[maybe_unused]] int removal(bool quiet) {
    if(HWND open=FindWindowW(L"PhaseEQNative",nullptr)) {
        DWORD id=0;
        GetWindowThreadProcessId(open,&id);
        HANDLE p=OpenProcess(SYNCHRONIZE,FALSE,id);
        PostMessageW(open,WM_CLOSE,0,0);
        if(p){WaitForSingleObject(p,10000);CloseHandle(p);}
    }
    if(!Windows::installed())return 0;
    if(!quiet && !question(L"Put your original sound back and remove Phase EQ?\n\n"
        L"Sound will stop for a moment and Windows will ask for permission. Your saved sounds are kept.",L"Remove"))return 1;
    Windows pc;
    return pc.undo(true);
}
}
#include "access.h"

#ifdef PHASE_TEST
#include "apptest.h"
#else
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int show) {
    int count=0;
    wchar_t** words=CommandLineToArgvW(GetCommandLineW(),&count);
    const auto word=[&](int i){return words && i<count?words[i]:L"";};
    // Both run by themselves, without a window. The first has administrator rights.
    if(!wcscmp(word(1),L"--setup"))return setUp(word(2),!wcscmp(word(3),L"--allow-unsigned"));
    if(!wcscmp(word(1),L"--remove"))return removal(!wcscmp(word(2),L"2")); // Windows Installer's number for silent.
    const bool welcome=!wcscmp(word(1),L"--welcome");
    CreateMutexW(nullptr,FALSE,L"Local\\PhaseEqualiserNative");
    if(GetLastError()==ERROR_ALREADY_EXISTS) {
        if(HWND open=FindWindowW(L"PhaseEQNative",nullptr)){if(IsIconic(open))ShowWindow(open,SW_RESTORE);SetForegroundWindow(open);return 0;}
    }
    static Windows pc;
    static App app;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)) || FAILED(openGraphics()) || !app.open(pc)) {
        MessageBoxW(nullptr,L"Phase EQ couldn’t open its window.",L"Phase EQ",MB_ICONERROR);
        return 1;
    }
    ShowWindow(app.window,app.showAs(show));
    if(welcome)app.welcome();
    MSG message;
    while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);}
    return int(message.wParam);
}
#endif
