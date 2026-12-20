using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using System.Windows.Input;

namespace Phase;

public partial class MainWindow
{
    EqSettings shown=new([]);
    double autoTrim;
    bool draftChanged,nativeSession;
    IEqOutput? link;
    EqLibrary curves=null!;
    string curveName="";
    EqSettings? savedCurve;
    EqSlot? other;
    bool isB,bypassed,switching,unwritten;
    int busyWrites;
    string? rejectedAt;
    string Side=>isB?"B":"A";
    static readonly Dictionary<string,Bell[]> presets=new[]{"Flat","Warm","Clarity","Electronic"}.ToDictionary(n=>n,Equalizer.Preset);
    string? curveNotice;
    readonly DispatcherTimer eqTimer=new(){Interval=TimeSpan.FromMilliseconds(100)};
    static string ApoPath=>Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"EqualizerAPO","config","config.txt");
    void InitEqBar()
    {
        Bar.EqRecall.Click+=EqLoad;
        Bar.SaveCurve.Click+=EqSave;
        Bar.SaveCopy.Click+=EqSaveAs;
        AttachEqMenu(Curve);
        TrimPanel.Changed+=Curve.SetPreamp;
        TrimPanel.Closed+=()=>Curve.Focus();
    }
    void AttachEqMenu(FrameworkElement target)
    {
        var menu=new ContextMenu{Style=(Style)EqPanel.FindResource("EqMenu")};
        target.ContextMenu=menu;
        target.ContextMenuOpening+=(_,e)=>{
            if(Curve.IsMouseCaptured || Shelf.IsVisible){e.Handled=true;return;}
            Curve.Focus();
            Point? position=target==Curve && e.CursorLeft>=0?Mouse.GetPosition(Curve):null;
            FillEqMenu(menu,position);
        };
    }
    void FillEqMenu(ContextMenu menu,Point? position)
    {
        menu.Items.Clear();
        // Popups are separate visual trees. Resolve colours from the current theme on each opening.
        foreach(string key in new[]{"Panel","Rail","Ink","Soft","Select"})menu.Resources[key]=EqPanel.FindResource(key);
        void Add(string label,string hint,Action action,bool enabled=true)
        {
            var item=new MenuItem{Style=(Style)EqPanel.FindResource("EqAction"),Header=label,
                InputGestureText=hint,IsEnabled=enabled};
            item.Click+=(_,_)=>action();
            menu.Items.Add(item);
        }
        var (index,frequency)=Curve.MenuTarget(position);
        if(index>=0)
        {
            Curve.SelectBand(index);
            var band=Curve.Bands[index];
            Add("Remove dot",$"{band.Hz:0.##} Hz",Curve.RemoveSelected);
            Add("Reset loudness","Double-click",()=>Curve.ReplaceSelected(band with {Db=0}),band.Db!=0);
            Add("Reset sharpness","Q 1",()=>Curve.ReplaceSelected(band with {Q=1}),band.Q!=1);
        }
        else
        {
            Add("Add dot",frequency is {} hz?$"{hz:0.#} Hz":"Largest gap",()=>Curve.AddBand(frequency),EqAdd.IsEnabled);
            Add("Save As…","Ctrl+Shift+S",()=>EqSaveAs(this,new()));
            Add("Copy filters","",()=>CopyEq(this,new()));
        }
    }
    void OpenEq(object sender,RoutedEventArgs e)
    {
        link=null;
        EqSettings? active=null;
        if(!EqOffline && WindowsOutput.Find(pickedOutput) is {} native)
        {
            OpenNative(native,new EqLibrary(Local.Root,native.Drafts));
            return;
        }
        if(!EqOffline)
        {
            try
            {
                var candidate=new ApoLink(ApoPath);
                active=candidate.Read();
                link=candidate;
            }
            catch(Exception){ /* Leave unknown APO configurations alone. */ }
        }
        StartEditor(new EqLibrary(EqOffline?Path.Combine(AppContext.BaseDirectory,"eq-test-data"):Local.Root),active,!EqOffline);
    }
    string? pickedOutput=null; // Set by the output picker, for this window only.
    void OpenNative(WindowsOutput native,EqLibrary library)
    {
        // Phase and Equalizer APO never share an output, even if this read fails.
        link=null;
        EqSettings? last=null,active=null;
        try{last=library.Restore()?.Current;}catch(Exception){ /* StartEditor reports it. */ }
        try{active=native.Read(last);link=native;}
        catch(Exception){ /* Leave an unknown curve alone. */ }
        StartEditor(library,active,true);
    }
    void StartEditor(EqLibrary source,EqSettings? active,bool restore,EqDraft? verifiedDraft=null)
    {
        eqTimer.Stop();
        nativeSession=link?.IsNative==true;
        eqTimer.Interval=TimeSpan.FromMilliseconds(nativeSession?20:100);
        EqPanel.Visibility=Visibility.Visible;
        curves=source;
        curveName="";savedCurve=null;curveNotice=null;
        other=null;isB=bypassed=unwritten=false;busyWrites=0;rejectedAt=null;
        EqDraft? draft=null;
        if(restore)
        {
            try
            {
                draft=verifiedDraft??curves.Restore();
                // Windows stores the volume, not who chose it. The draft remembers.
                if(draft!=null && active!=null && active.Gain==draft.Current.Gain &&
                    active.Bands.SequenceEqual(draft.Current.Bands))active=draft.Current;
                // Never attach a name to an unrelated live curve or a newer save from the other editor.
                if(draft!=null && (active==null || active.Same(draft.Current)))
                {
                    other=draft.Other is {Current:not null}?draft.Other:null;
                    isB=draft.IsB && other!=null;
                    bypassed=draft.Bypassed && link is {Enabled:false};
                    if(draft is {Name.Length:>0,Saved:not null} &&
                        curves.Read().TryGetValue(draft.Name,out var saved) && saved.Same(draft.Saved))
                    {
                        curveName=draft.Name;savedCurve=saved;
                    }
                }
                else draft=null;
            }
            catch(Exception){curveNotice="Couldn’t restore the last curve name.";}
        }
        Shelf.Visibility=Visibility.Collapsed;
        Curve.Edited-=EditEq;
        Curve.Inspect-=ReadEq;
        Curve.Inspect+=ReadEq;
        var initial=active??draft?.Current??new EqSettings(Equalizer.Preset("Flat"));
        Curve.Load(initial.Bands,initial.Preamp);
        if(draft!=null)Curve.SelectBand(draft.Selected);
        shown=Curve.Settings;
        ProfileStatus(shown);
        if(curveNotice!=null)ReadEq(curveNotice);
        draftChanged=false;
        Curve.Edited+=EditEq;
        eqTimer.Tick-=ApplyEq;
        eqTimer.Tick+=ApplyEq;
        lost=null;
        (link as WindowsOutput)?.Poll();
        watch.Tick-=WatchOutput;
        watch.Tick+=WatchOutput;
        watch.IsEnabled=link is WindowsOutput;
        EqStatus();
        TrimLabel();
        // Bring a curve from an older version up to the volume shown here.
        if(link?.Outdated==true)WriteEq(Curve.Settings);
        Curve.Focus();
    }
    partial void SwapHistory();
    void CompareEq(object sender,RoutedEventArgs e)
    {
        if((sender==SideB)==isB || Curve.IsMouseCaptured || Shelf.IsVisible || TrimPanel.IsVisible)return;
        Curve.Focus();
        var from=new EqSlot(Curve.Settings,curveName,savedCurve,Curve.Selected);
        // The first B starts as an independent copy. Saving it must never overwrite A.
        var target=other??new EqSlot(from.Current,"",null,from.Selected);
        eqTimer.Stop();
        draftChanged=true;
        if(link!=null && !bypassed && !WriteEq(target.Current.Shaped?target.Current:null))
        {
            // Keep the current draft and selection if the output rejects the switch.
            shown=from.Current;
            TrimLabel();
            return;
        }
        other=from;
        isB=!isB;
        curveName=target.Name;savedCurve=target.Saved;curveNotice=null;
        shown=target.Current;
        switching=true;
        try
        {
            Curve.Load(shown.Bands,shown.Preamp);
            Curve.SelectBand(target.Selected);
            SwapHistory();
        }
        finally{switching=false;}
        TrimLabel();EqStatus();
    }
    void ReadEq(string value)=>EqReadout.Text=value;
    void OpenTrim(object sender,RoutedEventArgs e)
    {
        if(Shelf.IsVisible)return;
        Curve.Focus();
        TrimLabel();
        TrimPanel.Open(autoTrim,Curve.Preamp,nativeSession);
    }
    void TrimLabel()
    {
        autoTrim=nativeSession?0:Equalizer.Trim(Curve.Bands);
        ShowTrim();
    }
    void ShowTrim()
    {
        EqTrim.Content=$"Volume  {Curve.Preamp??autoTrim:+0.0;-0.0;0.0} dB";
        bool risky=!nativeSession && Curve.Preamp>autoTrim;
        EqTrim.SetResourceReference(ForegroundProperty,Curve.Preamp==null?"Soft":risky?"EqBypass":"Second");
        EqTrim.ToolTip=Curve.Preamp==null?"Overall volume (preamp). Set automatically. Click to change.":
            risky?"Overall volume (preamp). This may distort.":"Overall volume (preamp). Set by you. Click to change.";
    }
    void EditEq()
    {
        var settings=Curve.Settings;
        ProfileStatus(settings);
        if(switching)return;
        if(TrimPanel.Visibility==Visibility.Visible)ShowTrim();
        if(shown.Same(settings))return;
        curveNotice=null;
        if(!eqTimer.IsEnabled)eqTimer.Start();
    }
    void ApplyEq(object? sender,EventArgs e)
    {
        eqTimer.Stop();
        TrimLabel();
        var settings=Curve.Settings;
        if(!unwritten && shown.Same(settings))return;
        shown=settings;
        draftChanged=true;
        // The timer retries by itself. Presets and closing wait for a brief reader.
        if(link!=null && !bypassed)WriteEq(settings.Shaped?settings:null,wait:sender!=eqTimer);
        else EqStatus();
    }
    readonly DispatcherTimer watch=new(){Interval=TimeSpan.FromMilliseconds(500)};
    string? lost;
    partial void OutputChanged();
    void WatchOutput(object? sender,EventArgs e)
    {
        if(EqPanel.Visibility!=Visibility.Visible || link is not WindowsOutput output){watch.Stop();return;}
        if(!output.Poll())return;
        if(output.Health==EqHealth.Lost){eqTimer.Stop();unwritten=false;lost=output.Name;link=null;watch.Stop();}
        EqStatus();
    }
    void EqStatus()
    {
        OutputChanged();
        bool active=link?.Enabled==true;
        bool shaped=Curve.Settings.Shaped;
        SideA.Tag=isB?null:"current";
        SideB.Tag=isB?"current":null;
        SideA.ToolTip="Hear version A  ·  Ctrl+1";
        SideB.ToolTip=other==null?"Make a second version to compare. It starts as a copy of A  ·  Ctrl+2":"Hear version B  ·  Ctrl+2";
        EqSwitch.Visibility=link!=null?Visibility.Visible:Visibility.Collapsed;
        EqSwitch.IsEnabled=active || shaped || bypassed; // Flat leaves nothing to switch off.
        EqSwitch.IsChecked=active;
        EqState.Visibility=link==null?Visibility.Visible:Visibility.Collapsed;
        EqState.Text=rejectedAt!=null?"Not connected":link==null?"Preview only":"";
        EqDetail.Text=rejectedAt!=null?$"Couldn’t save version {rejectedAt}. Close and reopen Phase EQ to reconnect.":
            lost!=null?$"Phase is no longer on {lost}. Close and reopen Phase EQ to reconnect.":
            link==null?"This is a preview. It isn’t changing your sound.":
            unwritten?"Waiting for Equalizer APO to accept the change.":
            link.Describe(Side,bypassed || shaped) is {} text?text:
            link.IsNative?active?$"Native · {Side} written · Audio unverified":bypassed?"Native · Bypassed":"Native · Flat":
            !active && (shaped || bypassed)?"EQ is off. You’re hearing the original sound.":
            !active?"No changes yet. Edits go to Equalizer APO on its own devices.":
            "Saved to Equalizer APO. It stays on after you close this window.";
        EqCopy.Visibility=link==null?Visibility.Visible:Visibility.Collapsed;
    }
    // Equalizer APO reads each edit as it lands, which can briefly block the next one.
    // Wait up to half a second for an explicit action. Drags retry on the timer instead.
    bool WriteEq(EqSettings? settings,bool wait=true)
    {
        for(int tries=wait?25:1;;)
        {
            try
            {
                link!.Apply(settings);
                unwritten=false;busyWrites=0;rejectedAt=null;EqStatus();return true;
            }
            catch(OutputBusyException) when(--tries>0){System.Threading.Thread.Sleep(20);}
            catch(OutputBusyException) when(++busyWrites<20)
            {
                // Retry the current side, including an edit that a blocked switch interrupted.
                unwritten=!bypassed;
                if(unwritten)eqTimer.Start();
                EqStatus();return false;
            }
            catch(Exception)
            {
                unwritten=false;busyWrites=0;eqTimer.Stop();
                rejectedAt=Side;
                link=null;EqStatus();return false;
            }
        }
    }
    void ToggleEq(object sender,RoutedEventArgs e)
    {
        if(link==null)return;
        eqTimer.Stop();TrimLabel();
        draftChanged=true;
        shown=Curve.Settings;
        bool disable=link.Enabled;
        if(WriteEq(disable || !shown.Shaped?null:shown)){bypassed=disable;EqStatus();}
    }
    void SaveEqDraft()
    {
        if(TrimPanel.Visibility==Visibility.Visible)TrimPanel.Close(true);
        if(eqTimer.IsEnabled)ApplyEq(null,EventArgs.Empty);
        // A rejected guest edit cannot serve as proof of the active profile on reopen.
        if(!draftChanged || (nativeSession && rejectedAt!=null))return;
        try{curves.Remember(new(Curve.Settings,curveName,savedCurve,other,isB,bypassed,Curve.Selected));draftChanged=false;}
        catch(Exception){Notice("Could not save the EQ draft.");}
    }
    void AddEqBand(object sender,RoutedEventArgs e)
    {
        Curve.Focus();Curve.AddBand();
    }
    void EqPreset(string name)
    {
        ResetPreset(name);
        ApplySelection();
    }
    void ApplySelection()
    {
        ApplyEq(null,EventArgs.Empty);
        if(!bypassed && !unwritten && link is {Enabled:false} && shown.Shaped)WriteEq(shown);
        Curve.Focus();
    }
    void ResetPreset(string name)
    {
        if(curveName.Length>0)draftChanged=true;
        curveName="";savedCurve=null;curveNotice=null;
        Curve.Load(Equalizer.Preset(name));
    }
    void ProfileStatus(EqSettings settings)
    {
        EqAdd.IsEnabled=settings.Bands.Length<Equalizer.MaxBands;
        string? preset=savedCurve==null && settings.Preamp==null?presets.FirstOrDefault(p=>settings.Bands.SequenceEqual(p.Value)).Key:null;
        Bar.EqProfile.Text=savedCurve!=null?curveName:preset??"Custom";
        System.Windows.Automation.AutomationProperties.SetName(Bar.EqRecall,"Load curve · "+Bar.EqProfile.Text);
        bool clean=savedCurve!=null && settings.Same(savedCurve);
        Bar.EqChange.Text=clean?"Saved":preset!=null?"Preset":"Unsaved";
        Bar.EqChange.SetResourceReference(ForegroundProperty,clean?"Second":preset!=null?"Soft":"Accent");
    }
    bool CurveShortcut(KeyEventArgs e)
    {
        if(TrimPanel.IsVisible)
        {
            if(Keyboard.Modifiers.HasFlag(ModifierKeys.Control) && e.Key is Key.S or Key.O)TrimPanel.Close(true);
            else return true;
        }
        if(e.Key==Key.B && Keyboard.Modifiers==ModifierKeys.None && EqSwitch.IsVisible && EqSwitch.IsEnabled && Keyboard.FocusedElement is not TextBox)
        {
            if(!e.IsRepeat)ToggleEq(this,e);
            return e.Handled=true;
        }
        if(Keyboard.Modifiers==ModifierKeys.Control && e.Key is Key.D1 or Key.D2)
        {
            if(!e.IsRepeat)CompareEq(e.Key==Key.D1?SideA:SideB,e);
            return e.Handled=true;
        }
        bool copy=Keyboard.Modifiers==(ModifierKeys.Control|ModifierKeys.Shift) && e.Key==Key.S;
        if(!copy && (Keyboard.Modifiers!=ModifierKeys.Control || e.Key is not (Key.S or Key.O)))return false;
        if(!e.IsRepeat)
        {
            if(copy)EqSaveAs(this,e);
            else if(e.Key==Key.S)EqSave(this,e);
            else EqLoad(this,e);
        }
        return e.Handled=true;
    }
    void EqSave(object sender,RoutedEventArgs e)
    {
        if(Shelf.Visibility==Visibility.Visible)return;
        if(savedCurve==null){ShowCurves(true);return;}
        Curve.Focus();
        var settings=Curve.Settings;
        try
        {
            curves.Save(curveName,settings,savedCurve);
            savedCurve=settings;draftChanged=true;ProfileStatus(settings);
            Bar.Saved();
            curveNotice="Saved";
        }
        catch(InvalidOperationException){curveNotice="Changed elsewhere · Use Save As";}
        catch(Exception){curveNotice="Save failed · Try again";}
        ReadEq(curveNotice);
    }
    void EqSaveAs(object sender,RoutedEventArgs e)=>ShowCurves(true);
    void EqLoad(object sender,RoutedEventArgs e)=>ShowCurves(false);
    void ShowCurves(bool saving)
    {
        if(Curve.Dragging || Shelf.Visibility==Visibility.Visible)return;
        if(IsActive)Curve.Focus(); // Commit numeric input before taking the snapshot.
        var snapshot=Curve.Settings;
        Shelf.Open(curves,saving?snapshot:null,curveName,presets,
            Bar.EqChange.Text=="Preset"?Bar.EqProfile.Text:null,EqPreset,(name,settings)=>{
            if(IsActive)Curve.Focus();
            if(name==null)return;
            curveName=name;savedCurve=settings??snapshot;draftChanged=true;
            if(settings!=null){Curve.Load(settings.Bands,settings.Preamp);ApplySelection();}
            ProfileStatus(savedCurve);
            if(settings==null)Bar.Saved();
            curveNotice=settings==null?"Saved":"Loaded";
            ReadEq(curveNotice);
        });
    }
    void CopyEq(object sender,RoutedEventArgs e)
    {
        try{Clipboard.SetText(Equalizer.Filters(Curve.Settings));EqReadout.Text="Copied Equalizer APO filters";}
        catch(Exception){EqReadout.Text="Clipboard unavailable";}
    }
}
