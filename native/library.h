#pragma once
#include <windows.h>
#include <dpapi.h>
#include <stdio.h>
#include <stdlib.h>
#include "curve.h"

// Saved sounds and the last session of each device. The files are the ones the C#
// editor uses: JSON, encrypted for this Windows account. Either app can open them.
namespace phase {
constexpr unsigned NameMax=128, SavedMax=256, TextMax=256;
template<size_t N> void copy(wchar_t (&to)[N],const wchar_t* from){wcsncpy(to,from?from:L"",N-1);to[N-1]=0;}

struct Entry { wchar_t name[NameMax]; Settings sound; };
struct Shelf {
    unsigned count=0;
    Entry* list=nullptr;
    ~Shelf(){free(list);}
    Shelf()=default;
    Shelf(const Shelf&)=delete;
    Shelf& operator=(const Shelf&)=delete;
    bool room(){if(!list)list=(Entry*)malloc(sizeof(Entry)*SavedMax);return list && count<SavedMax;}
    Entry* find(const wchar_t* name) const {
        for(unsigned i=0;i<count;++i)if(CompareStringOrdinal(list[i].name,-1,name,-1,TRUE)==CSTR_EQUAL)return &list[i];
        return nullptr;
    }
};
// One of the two versions being compared. Read from disk, so nothing in it is trusted.
struct Side {
    Settings current;
    wchar_t name[NameMax]={};
    bool kept=false; // True when it came from a saved sound.
    Settings saved;
    int selected=-1;
};
struct Draft { Side now,other; bool hasOther=false,isB=false,bypassed=false; };

class Text { // JSON out, as UTF-8.
    char* data=nullptr;
    size_t used=0,size=0;
public:
    ~Text(){free(data);}
    const char* bytes() const {return data;}
    size_t length() const {return used;}
    void put(const char* s,size_t n) {
        if(used+n>size) {
            size=(used+n)*2+256;
            char* more=(char*)realloc(data,size);
            if(!more)abort();
            data=more;
        }
        memcpy(data+used,s,n);used+=n;
    }
    void put(const char* s){put(s,strlen(s));}
    void number(double v){char b[40];snprintf(b,sizeof b,"%.17g",v);put(b);}
    void text(const wchar_t* s) {
        put("\"");
        for(;*s;++s) {
            char b[8];
            if(*s<32 || *s>126 || *s=='"' || *s=='\\')snprintf(b,sizeof b,"\\u%04x",unsigned(*s));
            else {b[0]=char(*s);b[1]=0;}
            put(b);
        }
        put("\"");
    }
    void sound(const Settings& s) {
        if(s.manual)put("{\"Bands\":");
        put("[");
        for(unsigned i=0;i<s.count;++i) {
            put(i?",{\"Hz\":":"{\"Hz\":");number(s.bands[i].hz);
            put(",\"Db\":");number(s.bands[i].db);
            put(",\"Q\":");number(s.bands[i].q);
            if(s.bands[i].kind!=Bell){put(",\"Kind\":");number(s.bands[i].kind);}
            put("}");
        }
        put("]");
        if(s.manual){put(",\"Preamp\":");number(s.preamp);put("}");}
    }
};
class Reader { // JSON in. Anything unexpected fails the whole file.
    const char *at,*end;
    int depth=0;
    void space(){while(at<end && (*at==' ' || *at=='\t' || *at=='\r' || *at=='\n'))++at;}
public:
    Reader(const char* s,size_t n):at(s),end(s+n){}
    bool is(char c){space();return at<end && *at==c;}
    bool take(char c){if(!is(c))return false;++at;return true;}
    bool word(const char* w){space();const size_t n=strlen(w);if(size_t(end-at)<n || memcmp(at,w,n))return false;at+=n;return true;}
    bool done(){space();return at==end;}
    bool number(double& v) {
        space();
        char b[64];
        unsigned n=0;
        while(at<end && n<63 && strchr("+-.eE0123456789",*at) && *at)b[n++]=*at++;
        b[n]=0;
        char* stop;
        v=strtod(b,&stop);
        return n && !*stop && isfinite(v);
    }
    // A name that does not fit fails, so that a rewrite can never shorten it.
    bool text(wchar_t* out,size_t room) {
        if(!take('"'))return false;
        size_t n=0;
        while(at<end && *at!='"') {
            unsigned c=(unsigned char)*at++;
            if(c=='\\') {
                if(at==end)return false;
                const char e=*at++;
                if(e=='u') {
                    if(end-at<4)return false;
                    c=0;
                    for(int i=0;i<4;++i) {
                        const char h=*at++;
                        const int d=h>='0' && h<='9'?h-'0':h>='a' && h<='f'?h-'a'+10:h>='A' && h<='F'?h-'A'+10:-1;
                        if(d<0)return false;
                        c=c*16+unsigned(d);
                    }
                } else {
                    const char* from="\"\\/bfnrt";
                    const char* f=strchr(from,e);
                    if(!e || !f)return false;
                    c=(unsigned char)"\"\\/\b\f\n\r\t"[f-from];
                }
            } else if(c>=0x80) {
                const int extra=c>=0xF0?3:c>=0xE0?2:c>=0xC0?1:-1;
                if(extra<0 || end-at<extra)return false;
                c&=0x3F>>extra;
                for(int i=0;i<extra;++i){if((*at&0xC0)!=0x80)return false;c=c<<6|(unsigned(*at++)&0x3F);}
                if(c>0xFFFF) {
                    if(n+2>=room)return false;
                    out[n++]=wchar_t(0xD7C0+(c>>10));
                    c=0xDC00|(c&0x3FF);
                }
            }
            if(!c || n+1>=room)return false;
            out[n++]=wchar_t(c);
        }
        out[n]=0;
        return take('"');
    }
    bool skip() {
        wchar_t text_[512];
        double v;
        if(++depth>32)return false;
        bool ok;
        if(is('"'))ok=text(text_,512);
        else if(is('{'))ok=object([&](const wchar_t*){return skip();});
        else if(is('['))ok=array([&]{return skip();});
        else ok=word("null") || word("true") || word("false") || number(v);
        --depth;
        return ok;
    }
    template<class F> bool object(F&& each) {
        if(!take('{'))return false;
        if(take('}'))return true;
        do {
            wchar_t key[NameMax];
            if(!text(key,NameMax) || !take(':') || !each(key))return false;
        } while(take(','));
        return take('}');
    }
    template<class F> bool array(F&& each) {
        if(!take('['))return false;
        if(take(']'))return true;
        do if(!each())return false; while(take(','));
        return take(']');
    }
    bool bands(Settings& s) {
        s.count=0;
        return array([&]{
            if(s.count==MaxBands)return false;
            Band b={};
            if(!object([&](const wchar_t* k){
                double v;
                if(!wcscmp(k,L"Kind")) {
                    if(!number(v) || (v!=Bell && v!=Low && v!=High))return false;
                    b.kind=unsigned(v);
                    return true;
                }
                double* to=!wcscmp(k,L"Hz")?&b.hz:!wcscmp(k,L"Db")?&b.db:!wcscmp(k,L"Q")?&b.q:nullptr;
                if(!to)return skip();
                if(!number(v))return false;
                *to=v;
                return true;
            }))return false;
            s.bands[s.count++]=b;
            return true;
        });
    }
    bool sound(Settings& s) {
        s={};
        bool found=false;
        if(is('['))return bands(s) && s.valid();
        return object([&](const wchar_t* k){
            if(!wcscmp(k,L"Bands"))return found=bands(s);
            if(!wcscmp(k,L"Preamp"))return s.manual=number(s.preamp);
            return skip();
        }) && found && s.manual && s.valid();
    }
    bool truth(bool& v){if(word("true"))v=true;else if(word("false"))v=false;else return false;return true;}
    bool side(const wchar_t* k,Side& s,bool& used) {
        used=true;
        if(!wcscmp(k,L"Name")){if(word("null")){s.name[0]=0;return true;}return text(s.name,NameMax);}
        if(!wcscmp(k,L"Saved")){if(word("null")){s.kept=false;return true;}return s.kept=sound(s.saved);}
        if(!wcscmp(k,L"Selected")){double v;if(!number(v))return false;s.selected=int(clamp(v,-1,MaxBands));return true;}
        used=false;
        return true;
    }
};

enum class Kept { Ok, Missing, Bad };
// Where the window was, in screen pixels, and the display scale those pixels were for.
struct Place { int left=0,top=0,width=0,height=0,dpi=0; bool full=false; };
class Library {
public:
    wchar_t root[MAX_PATH]={};
    // %LOCALAPPDATA%\Phase unless a test supplies its own folder.
    bool open(const wchar_t* folder=nullptr) {
        if(folder)copy(root,folder);
        else {
            wchar_t base[MAX_PATH];
            const DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",base,MAX_PATH);
            if(!n || n>MAX_PATH-60)return false;
            swprintf(root,MAX_PATH,L"%ls\\Phase",base);
        }
        return folderExists(root);
    }
    // Each device keeps its own session under its Windows ID. Saved sounds are shared.
    void session(const wchar_t* id,wchar_t (&path)[MAX_PATH],bool create) const {
        const wchar_t* device=id?wcschr(id,L'}'):nullptr;
        wchar_t name[64]=L"Preview";
        if(device && wcslen(device)>4) {
            copy(name,device+3); // After "}.{"
            if(wchar_t* close=wcschr(name,L'}'))*close=0;
        }
        swprintf(path,MAX_PATH,L"%ls\\Outputs",root);
        if(create)folderExists(path);
        swprintf(path,MAX_PATH,L"%ls\\Outputs\\%ls",root,name);
        if(create)folderExists(path);
        swprintf(path,MAX_PATH,L"%ls\\Outputs\\%ls\\eq-session",root,name);
    }
    Kept restore(const wchar_t* id,Draft& d) const {
        wchar_t path[MAX_PATH];
        session(id,path,false);
        bool found=false;
        d=Draft();
        const Kept kept=load(path,[&](Reader& r){return r.object([&](const wchar_t* k){
            bool used;
            if(!r.side(k,d.now,used))return false;
            if(used)return true;
            if(!wcscmp(k,L"Bands")){if(r.word("null"))return true;return found=r.sound(d.now.current);}
            if(!wcscmp(k,L"IsB"))return r.truth(d.isB);
            if(!wcscmp(k,L"Bypassed"))return r.truth(d.bypassed);
            if(wcscmp(k,L"Other"))return r.skip();
            if(r.word("null"))return true;
            return r.object([&](const wchar_t* o){
                if(!r.side(o,d.other,used))return false;
                if(used)return true;
                if(wcscmp(o,L"Current"))return r.skip();
                if(r.word("null"))return true;
                return d.hasOther=r.sound(d.other.current);
            });
        });});
        return kept==Kept::Ok && !found?Kept::Missing:kept;
    }
    // When a device's session was last saved. 0 is never.
    ULONGLONG when(const wchar_t* id) const {
        wchar_t path[MAX_PATH];
        WIN32_FILE_ATTRIBUTE_DATA about;
        session(id,path,false);
        if(!GetFileAttributesExW(path,GetFileExInfoStandard,&about))return 0;
        return ULONGLONG(about.ftLastWriteTime.dwHighDateTime)<<32|about.ftLastWriteTime.dwLowDateTime;
    }
    bool remember(const wchar_t* id,const Draft& d) const {
        Text t;
        const auto rest=[&](const Side& s){
            t.put(",\"Name\":");t.text(s.name);
            t.put(",\"Saved\":");if(s.kept)t.sound(s.saved);else t.put("null");
        };
        char n[48];
        t.put("{\"Bands\":");t.sound(d.now.current);rest(d.now);
        t.put(",\"Other\":");
        if(d.hasOther) {
            t.put("{\"Current\":");t.sound(d.other.current);rest(d.other);
            snprintf(n,sizeof n,",\"Selected\":%d}",d.other.selected);t.put(n);
        } else t.put("null");
        t.put(d.isB?",\"IsB\":true":",\"IsB\":false");
        t.put(d.bypassed?",\"Bypassed\":true":",\"Bypassed\":false");
        snprintf(n,sizeof n,",\"Selected\":%d}",d.now.selected);t.put(n);
        wchar_t path[MAX_PATH];
        session(id,path,true);
        Lock lock(*this);
        return lock.held && store(path,t);
    }
    bool place(Place& p) const {
        wchar_t path[MAX_PATH];
        swprintf(path,MAX_PATH,L"%ls\\eq-window",root);
        Place was;
        if(load(path,[&](Reader& r){return r.object([&](const wchar_t* k){
            if(!wcscmp(k,L"Full"))return r.truth(was.full);
            int* to=!wcscmp(k,L"Left")?&was.left:!wcscmp(k,L"Top")?&was.top:!wcscmp(k,L"Width")?&was.width:
                !wcscmp(k,L"Height")?&was.height:!wcscmp(k,L"Dpi")?&was.dpi:nullptr;
            double v;
            if(!to)return r.skip();
            if(!r.number(v) || !(v>=-100000 && v<=100000))return false;
            *to=int(v);
            return true;
        });})!=Kept::Ok || was.width<=0 || was.height<=0 || was.dpi<48 || was.dpi>960)return false;
        p=was;
        return true;
    }
    bool rememberPlace(const Place& p) const {
        if(!root[0])return false;
        Text t;
        char n[160];
        wchar_t path[MAX_PATH];
        snprintf(n,sizeof n,"{\"Left\":%d,\"Top\":%d,\"Width\":%d,\"Height\":%d,\"Dpi\":%d,\"Full\":%s}",
            p.left,p.top,p.width,p.height,p.dpi,p.full?"true":"false");
        t.put(n);
        swprintf(path,MAX_PATH,L"%ls\\eq-window",root);
        return store(path,t);
    }
    // Sounds that only this app can read live in a file of their own. The player and the C#
    // editor share the first file. They would flatten a shelf into a bell the next time they
    // saved, and refuse the whole file over a volume above +6. See Settings::onlyOurs.
    Kept read(Shelf& shelf) const {
        shelf.count=0;
        const Kept bells=readBells(shelf);
        if(bells==Kept::Bad)return bells;
        const unsigned first=shelf.count;
        const Kept more=each(L"eq-curves-shelves",[&](const wchar_t* k,Reader& r){
            Entry* old=shelf.find(k);
            if(old && old>=shelf.list+first)return false;
            // The other editor can't see this name, so it may have used it as well. Keep both.
            if(old && !spare(shelf,old))return false;
            return entry(shelf,k,r);
        });
        return more==Kept::Bad?more:Kept::Ok;
    }
    enum class Saved { Ok, Changed, Failed, Taken };
    Saved rename(const wchar_t* name,const wchar_t* as) const {
        if(!as[wcsspn(as,L" \t")])return Saved::Failed;
        Lock lock(*this);
        Shelf shelf;
        if(!lock.held || read(shelf)!=Kept::Ok)return Saved::Failed;
        Entry *e=shelf.find(name),*there=shelf.find(as);
        if(!e)return Saved::Changed;
        if(there && there!=e)return Saved::Taken; // The same name in other capitals is fine.
        copy(e->name,as);
        return write(shelf,e->sound.onlyOurs());
    }
private:
    static bool entry(Shelf& shelf,const wchar_t* k,Reader& r) {
        if(!k[wcsspn(k,L" \t")] || shelf.find(k) || !shelf.room())return false;
        Entry& e=shelf.list[shelf.count];
        copy(e.name,k);
        if(!r.sound(e.sound))return false;
        ++shelf.count;
        return true;
    }
    static bool spare(Shelf& shelf,Entry* e) {
        wchar_t name[NameMax],base[NameMax-8];
        copy(base,e->name);
        for(int n=2;n<100;++n) {
            swprintf(name,NameMax,L"%ls (%d)",base,n);
            if(!shelf.find(name)){copy(e->name,name);return true;}
        }
        return false;
    }
    template<class F> Kept each(const wchar_t* file,F&& use) const {
        wchar_t path[MAX_PATH];
        swprintf(path,MAX_PATH,L"%ls\\%ls",root,file);
        return load(path,[&](Reader& r){return r.object([&](const wchar_t* k){return use(k,r);});});
    }
    Kept readBells(Shelf& shelf) const {
        wchar_t path[MAX_PATH];
        const Kept kept=each(L"eq-curves",[&](const wchar_t* k,Reader& r){return entry(shelf,k,r);});
        if(kept!=Kept::Missing)return kept;
        // The player's single favourite, from before sounds had names.
        swprintf(path,MAX_PATH,L"%ls\\eq-favorite",root);
        if(!shelf.room())return Kept::Bad;
        const Kept old=load(path,[&](Reader& r){return r.bands(shelf.list[0].sound) && shelf.list[0].sound.valid();});
        if(old==Kept::Ok){copy(shelf.list[0].name,L"My curve");shelf.count=1;}
        return old==Kept::Missing?Kept::Ok:old;
    }
public:
    // Read again under the lock, so one window cannot discard another's newer save.
    Saved save(const wchar_t* name,const Settings& sound,const Settings* expected) const {
        if(!name[wcsspn(name,L" \t")] || !sound.valid())return Saved::Failed;
        Lock lock(*this);
        Shelf shelf;
        if(!lock.held || read(shelf)!=Kept::Ok)return Saved::Failed;
        Entry* old=shelf.find(name);
        if(old?!expected || !old->sound.is(*expected):expected!=nullptr)return Saved::Changed;
        if(!old) {
            if(!shelf.room())return Saved::Failed;
            old=&shelf.list[shelf.count++];
            copy(old->name,name);
        } else if(old->sound.is(sound))return Saved::Ok;
        old->sound=sound;
        return write(shelf,sound.onlyOurs());
    }
    Saved forget(const wchar_t* name) const {
        Lock lock(*this);
        Shelf shelf;
        if(!lock.held || read(shelf)!=Kept::Ok)return Saved::Failed;
        Entry* old=shelf.find(name);
        if(!old)return Saved::Changed;
        *old=shelf.list[--shelf.count];
        return write(shelf);
    }
private:
    struct Lock {
        HANDLE file;
        bool held;
        explicit Lock(const Library& l) {
            wchar_t path[MAX_PATH];
            swprintf(path,MAX_PATH,L"%ls\\eq-curves.lock",l.root);
            file=CreateFileW(path,GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
            held=file!=INVALID_HANDLE_VALUE;
        }
        ~Lock(){if(held)CloseHandle(file);}
        Lock(const Lock&)=delete;
        Lock& operator=(const Lock&)=delete;
    };
    static bool folderExists(const wchar_t* path){return CreateDirectoryW(path,nullptr) || GetLastError()==ERROR_ALREADY_EXISTS;}
    // A sound that gains or loses a shelf moves between the files. It is written to the new
    // one first, so a crash in between leaves two copies and never none.
    Saved write(const Shelf& shelf,bool oursFirst=false) const {
        return half(shelf,oursFirst) && half(shelf,!oursFirst)?Saved::Ok:Saved::Failed;
    }
    bool half(const Shelf& shelf,bool ours) const {
        Text t;
        wchar_t path[MAX_PATH];
        unsigned n=0;
        t.put("{");
        for(unsigned i=0;i<shelf.count;++i)if(shelf.list[i].sound.onlyOurs()==ours) {
            if(n++)t.put(",");
            t.text(shelf.list[i].name);t.put(":");t.sound(shelf.list[i].sound);
        }
        t.put("}");
        swprintf(path,MAX_PATH,ours?L"%ls\\eq-curves-shelves":L"%ls\\eq-curves",root);
        if(ours && !n && GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES)return true;
        return store(path,t);
    }
    template<class F> static Kept load(const wchar_t* path,F&& parse) {
        HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(file==INVALID_HANDLE_VALUE) {
            const DWORD e=GetLastError();
            return e==ERROR_FILE_NOT_FOUND || e==ERROR_PATH_NOT_FOUND?Kept::Missing:Kept::Bad;
        }
        LARGE_INTEGER size={};
        DWORD got=0;
        GetFileSizeEx(file,&size);
        BYTE* sealed=size.QuadPart>0 && size.QuadPart<(16<<20)?(BYTE*)malloc(size_t(size.QuadPart)):nullptr;
        const bool all=sealed && ReadFile(file,sealed,DWORD(size.QuadPart),&got,nullptr) && got==size.QuadPart;
        CloseHandle(file);
        DATA_BLOB in={got,sealed},out={};
        bool ok=all && CryptUnprotectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out);
        if(ok){Reader r((const char*)out.pbData,out.cbData);ok=parse(r) && r.done();}
        LocalFree(out.pbData);free(sealed);
        return ok?Kept::Ok:Kept::Bad;
    }
    // Written beside the old file, then swapped in. A crash leaves one or the other.
    static bool store(const wchar_t* path,const Text& t) {
        DATA_BLOB in={DWORD(t.length()),(BYTE*)t.bytes()},out={};
        if(!CryptProtectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))return false;
        wchar_t stage[MAX_PATH+8];
        swprintf(stage,MAX_PATH+8,L"%ls.tmp",path);
        HANDLE file=CreateFileW(stage,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        DWORD wrote=0;
        bool ok=file!=INVALID_HANDLE_VALUE && WriteFile(file,out.pbData,out.cbData,&wrote,nullptr) && wrote==out.cbData;
        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
        LocalFree(out.pbData);
        return ok && MoveFileExW(stage,path,MOVEFILE_REPLACE_EXISTING);
    }
};
}
