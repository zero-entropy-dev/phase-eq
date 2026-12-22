#pragma once
#include <uiautomation.h>

// Tells screen readers and other assistive tools what is on screen, from the same list
// of items the mouse and keyboard use. Calls arrive on the window's own thread.
namespace {
struct Node final: IRawElementProviderSimple, IRawElementProviderFragment, IRawElementProviderFragmentRoot,
    IInvokeProvider, IToggleProvider, IValueProvider, IRangeValueProvider {
    App& app;
    const int id; // None is the window itself.
    LONG refs=1;
    Node(App& a,int i):app(a),id(i){}

    static Node* make(App& a,int i) {
        void* p=calloc(1,sizeof(Node));
        return p?new(p) Node(a,i):nullptr;
    }
    static void* operator new(size_t,void* at) noexcept {return at;}
    static void operator delete(void*) noexcept {}
    static void operator delete(void*,void*) noexcept {}
    bool field() const {return id>=PitchField && id<=VolumeField;}
    bool dot() const {return isDot(id);}
    bool row() const {return isRow(id);}
    bool reply() const {return id==AskNo || id==AskYes;}
    bool range() const {return dot() || id==VolumeSlider;}
    static int parent(int of){return isDot(of)?int(GraphItem):isRow(of)?int(MenuPanel):of>AskPanel && of<=AskYes?int(AskPanel):int(None);}
    Item* here() const {return IsWindow(app.window)?app.item(id):nullptr;}
    HRESULT alive() const {return id==None?(IsWindow(app.window)?S_OK:UIA_E_ELEMENTNOTAVAILABLE):here()?S_OK:UIA_E_ELEMENTNOTAVAILABLE;}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID want,void** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(want==__uuidof(IUnknown) || want==__uuidof(IRawElementProviderSimple))*out=static_cast<IRawElementProviderSimple*>(this);
        else if(want==__uuidof(IRawElementProviderFragment))*out=static_cast<IRawElementProviderFragment*>(this);
        else if(want==__uuidof(IRawElementProviderFragmentRoot) && id==None)*out=static_cast<IRawElementProviderFragmentRoot*>(this);
        else if(want==__uuidof(IInvokeProvider))*out=static_cast<IInvokeProvider*>(this);
        else if(want==__uuidof(IToggleProvider))*out=static_cast<IToggleProvider*>(this);
        else if(want==__uuidof(IValueProvider))*out=static_cast<IValueProvider*>(this);
        else if(want==__uuidof(IRangeValueProvider))*out=static_cast<IRangeValueProvider*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return ULONG(InterlockedIncrement(&refs));}
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n=InterlockedDecrement(&refs);
        if(!n)free(static_cast<void*>(this));
        return ULONG(n);
    }

    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override {
        *out=ProviderOptions(ProviderOptions_ServerSideProvider|ProviderOptions_UseComThreading);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern,IUnknown** out) override {
        *out=nullptr;
        const bool side=id==SideA || id==SideB,power=id==PowerItem && app.editor.linked && !app.editor.blocked();
        const bool has=pattern==UIA_InvokePatternId?id==DeviceItem || id==SoundItem || id==FlatItem || id==UndoItem || id==HelpItem || row() || reply() || (id==PowerItem && !power):
            pattern==UIA_TogglePatternId?side || power || ticked():
            pattern==UIA_ValuePatternId?field() || id==DeviceItem || id==SoundItem || id==GraphItem:
            pattern==UIA_RangeValuePatternId?range():false;
        if(!has)return S_OK;
        *out=pattern==UIA_InvokePatternId?static_cast<IUnknown*>(static_cast<IInvokeProvider*>(this)):
            pattern==UIA_TogglePatternId?static_cast<IUnknown*>(static_cast<IToggleProvider*>(this)):
            pattern==UIA_ValuePatternId?static_cast<IUnknown*>(static_cast<IValueProvider*>(this)):
            static_cast<IUnknown*>(static_cast<IRangeValueProvider*>(this));
        AddRef();
        return S_OK;
    }
    static void text(VARIANT* out,const wchar_t* s){out->vt=VT_BSTR;out->bstrVal=SysAllocString(s);}
    static void truth(VARIANT* out,bool b){out->vt=VT_BOOL;out->boolVal=b?VARIANT_TRUE:VARIANT_FALSE;}
    bool ticked() const {return row() && id-RowItem<int(app.menu.count) && app.menu.rows[id-RowItem].ticked;}
    bool focused() const {
        if(GetFocus()!=app.window)return false;
        if(app.asking)return id==app.askOn;
        if(app.menu.count && app.menu.current>=0)return id==RowItem+app.menu.current;
        return dot()?app.focus==GraphItem && app.curve.selected==id-Dot:id!=None && app.focus==id && !(id==GraphItem && app.curve.selected>=0);
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property,VARIANT* out) override {
        VariantInit(out);
        if(id==None) {
            if(property==UIA_NamePropertyId)text(out,L"Phase EQ");
            return S_OK;
        }
        const Item* i=here();
        if(!i)return UIA_E_ELEMENTNOTAVAILABLE;
        switch(property) {
            case UIA_NamePropertyId:text(out,id==AskText?app.askBody:i->name);break;
            case UIA_IsDialogPropertyId:if(id==AskPanel)truth(out,true);break;
            case UIA_AcceleratorKeyPropertyId:if(row() && !ticked() && i->value[0])text(out,i->value);break;
            case UIA_AutomationIdPropertyId: {
                wchar_t s[16];
                swprintf(s,16,L"item%d",id);
                text(out,s);
                break;
            }
            case UIA_OrientationPropertyId:if(id==VolumeSlider){out->vt=VT_I4;out->lVal=OrientationType_Vertical;}break;
            case UIA_HelpTextPropertyId:
                if(id==HelpItem) {
                    wchar_t all[1200]=L"";
                    for(const Shortcut& s:shortcuts) {
                        const size_t n=wcslen(all);
                        swprintf(all+n,1200-n,L"%ls: %ls. ",s.what,s.how);
                    }
                    text(out,all);
                } else if(i->tip[0] && id!=StatusItem)text(out,i->tip);break;
            case UIA_ControlTypePropertyId:
                out->vt=VT_I4;
                out->lVal=range()?UIA_SliderControlTypeId:field()?UIA_EditControlTypeId:row()?UIA_MenuItemControlTypeId:id==MenuPanel?UIA_MenuControlTypeId:
                    id==GraphItem || id==AskPanel?UIA_GroupControlTypeId:id==StatusItem || id==AskText?UIA_TextControlTypeId:UIA_ButtonControlTypeId;
                break;
            case UIA_IsEnabledPropertyId:truth(out,i->enabled);break;
            case UIA_IsKeyboardFocusablePropertyId:truth(out,i->enabled && (i->focusable || dot() || row() || reply()));break;
            case UIA_HasKeyboardFocusPropertyId:truth(out,focused());break;
            case UIA_IsControlElementPropertyId:case UIA_IsContentElementPropertyId:truth(out,true);break;
            case UIA_LiveSettingPropertyId:if(id==StatusItem){out->vt=VT_I4;out->lVal=1;}break; // Polite.
            case UIA_ItemStatusPropertyId:if(id==SideA || id==SideB || ticked())text(out,i->value);break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override {
        *out=nullptr;
        return id==None?UiaHostProviderFromHwnd(app.window,out):S_OK;
    }

    // Dots sit inside the graph, rows inside their menu, answers inside their question.
    int child(bool first) const {
        int found=-1;
        for(unsigned k=0;k<app.count;++k)if(app.items[k].id!=id && parent(app.items[k].id)==id){found=app.items[k].id;if(first)break;}
        return found;
    }
    int neighbour(bool forward) const {
        int last=None;
        bool passed=false;
        for(unsigned k=0;k<app.count;++k) {
            const int other=app.items[k].id;
            if(parent(other)!=parent(id))continue;
            if(passed && forward)return other;
            if(other==id){if(!forward)return last;passed=true;}
            last=other;
        }
        return None;
    }
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection way,IRawElementProviderFragment** out) override {
        *out=nullptr;
        if(FAILED(alive()))return UIA_E_ELEMENTNOTAVAILABLE;
        int to=-1;
        const bool holds=id==None || id==GraphItem || id==MenuPanel || id==AskPanel;
        switch(way) {
            case NavigateDirection_Parent:if(id!=None)to=parent(id);break;
            case NavigateDirection_NextSibling:case NavigateDirection_PreviousSibling:
                if(id!=None){to=neighbour(way==NavigateDirection_NextSibling);if(to==None)to=-1;}
                break;
            case NavigateDirection_FirstChild:case NavigateDirection_LastChild:if(holds)to=child(way==NavigateDirection_FirstChild);break;
        }
        if(to>=0)*out=make(app,to);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override {
        *out=nullptr;
        if(id==None)return S_OK;
        const int parts[]={UiaAppendRuntimeId,id};
        *out=SafeArrayCreateVector(VT_I4,0,2);
        if(!*out)return E_OUTOFMEMORY;
        for(LONG k=0;k<2;++k)SafeArrayPutElement(*out,&k,(void*)&parts[k]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
        *out={};
        const Item* i=here();
        if(!i)return id==None?S_OK:UIA_E_ELEMENTNOTAVAILABLE;
        POINT p={LONG(i->at.x*app.scale),LONG(i->at.y*app.scale)};
        ClientToScreen(app.window,&p);
        *out={double(p.x),double(p.y),i->at.w*app.scale,i->at.h*app.scale};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override {*out=nullptr;return S_OK;}
    HRESULT STDMETHODCALLTYPE SetFocus() override {
        const Item* i=here();
        if(!i)return UIA_E_ELEMENTNOTAVAILABLE;
        if(!i->enabled)return UIA_E_ELEMENTNOTENABLED;
        ::SetFocus(app.window);
        app.showFocus=app.keys=true;
        if(row()){app.menu.current=id-RowItem;app.refresh();app.access(id,true);}
        else if(reply()){app.askOn=id;app.refresh();app.access(id,true);}
        else if(dot()){app.focus=GraphItem;app.pick(id-Dot);}
        else if(i->focusable)app.moveFocus(id);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        *out=make(app,None);
        return *out?S_OK:E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x,double y,IRawElementProviderFragment** out) override {
        *out=nullptr;
        POINT s={LONG(x),LONG(y)};
        ScreenToClient(app.window,&s);
        const Point p={s.x/app.scale,s.y/app.scale};
        int to=app.under(p);
        if(to==GraphItem){const int d=app.curve.hit(p);if(d>=0)to=Dot+d;}
        if(to!=None)*out=make(app,to);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFocus_(IRawElementProviderFragment** out) {
        *out=nullptr;
        if(::GetFocus()!=app.window)return S_OK;
        *out=make(app,app.asking?app.askOn:app.menu.count && app.menu.current>=0?RowItem+app.menu.current:
            app.focus==GraphItem && app.curve.selected>=0?Dot+app.curve.selected:app.focus);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) override {return GetFocus_(out);}
    static HWND GetFocus(){return ::GetFocus();}

    // A menu would hold up the caller, so the window does it afterwards.
    HRESULT act() {
        const Item* i=here();
        if(!i)return UIA_E_ELEMENTNOTAVAILABLE;
        if(!i->enabled)return UIA_E_ELEMENTNOTENABLED;
        PostMessageW(app.window,WM_ACTIVATEITEM,WPARAM(id),0);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke() override {return act();}
    HRESULT STDMETHODCALLTYPE Toggle() override {return act();}
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* out) override {
        const bool on=row()?ticked():id==PowerItem?app.editor.enabled:(id==SideB)==app.editor.isB;
        *out=on?ToggleState_On:ToggleState_Off;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override {
        const Item* i=here();
        if(!i)return UIA_E_ELEMENTNOTAVAILABLE;
        if(!field())return UIA_E_INVALIDOPERATION;
        if(!i->enabled)return UIA_E_ELEMENTNOTENABLED;
        const bool ok=value && app.set(id,value);
        app.refresh();
        return ok?S_OK:E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override {
        const Item* i=here();
        *out=i?SysAllocString(i->value):nullptr;
        return i?S_OK:UIA_E_ELEMENTNOTAVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        const Item* i=here();
        if(!i || !range())return UIA_E_ELEMENTNOTAVAILABLE;
        if(!i->enabled)return UIA_E_ELEMENTNOTENABLED;
        if(!dot()) {
            if(!(value>=-24 && value<=MostVolume))return E_INVALIDARG;
            app.curve.volume(value);
            app.touched(true);
            return S_OK;
        }
        if(!(value>=-12 && value<=12))return E_INVALIDARG;
        app.curve.selected=id-Dot;
        Band b=app.curve.bands[id-Dot];
        b.db=value;
        app.curve.replace(b);
        app.touched(true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Value(double* out) override {
        if(!here() || !range())return UIA_E_ELEMENTNOTAVAILABLE;
        *out=dot()?app.curve.bands[id-Dot].db:app.editor.volume();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override {*out=!field() && !range();return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Maximum(double* out) override {*out=dot()?12:MostVolume;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Minimum(double* out) override {*out=dot()?-12:-24;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* out) override {*out=3;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* out) override {*out=.5;return S_OK;}
};

LRESULT App::object(WPARAM w,LPARAM l) {
    if(!w && !l){UiaReturnRawElementProvider(window,0,0,nullptr);return 0;}
    if(LONG(l)!=UiaRootObjectId)return 0;
    Node* root=Node::make(*this,None);
    if(!root)return 0;
    const LRESULT r=UiaReturnRawElementProvider(window,w,l,root);
    root->Release();
    return r;
}
void App::access(int id,bool focusMoved) {
    if(!window || !UiaClientsAreListening())return;
    arrange();
    const Item* i=item(id);
    if(!i)return;
    Node* n=Node::make(*this,id);
    if(!n)return;
    if(focusMoved)UiaRaiseAutomationEvent(n,UIA_AutomationFocusChangedEventId);
    else if(id==StatusItem)UiaRaiseAutomationEvent(n,UIA_LiveRegionChangedEventId);
    else {
        VARIANT was,now;
        VariantInit(&was);VariantInit(&now);
        PROPERTYID property=UIA_ValueValuePropertyId;
        if(isDot(id) || id==VolumeSlider){property=UIA_RangeValueValuePropertyId;now.vt=VT_R8;n->get_Value(&now.dblVal);}
        else if(id==SideA || id==SideB || (id==PowerItem && editor.linked && !editor.blocked())) {
            ToggleState s;
            n->get_ToggleState(&s);
            property=UIA_ToggleToggleStatePropertyId;now.vt=VT_I4;now.lVal=s;
        } else Node::text(&now,i->value);
        UiaRaiseAutomationPropertyChangedEvent(n,property,was,now);
        VariantClear(&now);
    }
    n->Release();
}
void App::announce(int id,bool opened) {
    if(!window || !UiaClientsAreListening())return;
    arrange();
    Node* n=item(id)?Node::make(*this,id):nullptr;
    if(!n)return;
    UiaRaiseAutomationEvent(n,id==MenuPanel?(opened?UIA_MenuOpenedEventId:UIA_MenuClosedEventId):UIA_LayoutInvalidatedEventId);
    n->Release();
}
}
