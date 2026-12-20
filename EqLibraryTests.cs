using System.IO;
using System.Windows;
using System.Windows.Controls;

namespace Phase;

public partial class MainWindow
{
    void SaveTestCurve(string name)
    {
        Bar.SaveCopy.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Shelf.CurveName.Text=name;
        Shelf.Confirm.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        if(Shelf.Visibility==Visibility.Visible)throw new Exception(Shelf.Message.Text);
    }
    void ChooseTestPreset(string name)
    {
        Bar.EqRecall.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        var choice=Shelf.BuiltIn.Children.OfType<Button>().Single(b=>Equals(b.Tag,name));
        choice.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    }
    void TestBandMenu(Point center,Action<bool,string> check)
    {
        var menu=Curve.ContextMenu!;
        MenuItem ActionItem(string name)=>menu.Items.OfType<MenuItem>().Single(i=>Equals(i.Header,name));
        void Click(string name)=>ActionItem(name).RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        var flat=Curve.Bands;
        Curve.SelectBand(0);
        FillEqMenu(menu,center);
        check(Curve.Selected==5 && !eqTimer.IsEnabled && !ActionItem("Reset loudness").IsEnabled &&
            Curve.Bands.SequenceEqual(flat),"Right-click targets the actual handle without an edit");
        Click("Remove dot");
        check(Curve.Bands.SequenceEqual(flat.Where(b=>b.Hz!=1000)),"Remove only the right-clicked band");
        int selection=Curve.Selected;
        var blank=new Point(center.X,20);
        FillEqMenu(menu,blank);
        check(Curve.Selected==selection && !menu.Items.OfType<MenuItem>().Any(i=>Equals(i.Header,"Remove dot")),
            "Blank space cannot remove the selected band");
        Click("Add dot");
        check(Curve.Bands.SequenceEqual(flat),"Insert a neutral band at the clicked frequency");
        Curve.ReplaceSelected(new Bell(1000,4,.6));
        FillEqMenu(menu,null);Click("Reset loudness");
        check(Curve.Current==new Bell(1000,0,.6),"Reset gain preserves width and frequency");
        FillEqMenu(menu,null);Click("Reset sharpness");
        ApplyEq(null,EventArgs.Empty);
        check(Curve.Bands.SequenceEqual(flat) && Bar.EqChange.Text=="Saved","Reset width restores the original curve");
    }
    void LoadTestCurve(string name)
    {
        Bar.EqRecall.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        var choice=Shelf.Choices.Children.OfType<Button>().Single(b=>Equals(b.Tag,name));
        choice.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    }
    void TestPreamp(Action<bool,string> check)
    {
        var flat=Curve.Bands;
        EqTrim.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        check(TrimPanel.Visibility==Visibility.Visible && Curve.Preamp==null && !eqTimer.IsEnabled,
            "Opening preamp leaves Auto and audio alone");
        TrimPanel.Level.Value=-5.5;
        check(Curve.Preamp==-5.5 && eqTimer.IsEnabled && Curve.Bands.SequenceEqual(flat),
            "Slider changes preamp independently of the bands");
        TrimPanel.ValueBox.Text="99";
        TrimPanel.Close(true);
        check(Curve.Preamp==-5.5,"Reject out-of-range gain");
        ApplyEq(null,EventArgs.Empty);
        check(link?.Enabled!=false && Equalizer.Filters(Curve.Settings).StartsWith("Preamp: -5.5 dB"),
            "Flat bands with manual gain enable EQ and export the correct preamp");
        if(link is ApoLink output)
        {
            check(output.Read()!.Same(Curve.Settings),"Manual gain survives APO file reload");
            ToggleEq(this,new());check(output.Read()==null,"Bypass removes manual preamp");
            ToggleEq(this,new());check(output.Read()?.Preamp==-5.5,"Resume restores manual preamp");
        }
        SaveTestCurve("Quiet");
        SaveEqDraft();
        StartEditor(curves,null,true);
        check(Curve.Preamp==-5.5 && Bar.EqChange.Text=="Saved","Preamp survives draft reopen");
        var saved=curves.Read()["Quiet"];
        bool stale=false;
        try{curves.Save("Quiet",new(flat,1),new(flat));}catch(InvalidOperationException){stale=true;}
        check(stale && saved.Same(curves.Read()["Quiet"]),"An older Auto setting cannot overwrite a manual preamp");
        EqTrim.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        TrimPanel.ValueBox.Text="0";
        TrimPanel.Close(true);
        check(Curve.Preamp==0 && Bar.EqChange.Text=="Unsaved","A manual zero is distinct from automatic gain");
        Curve.ReplaceSelected(Curve.Current!.Value with {Db=6});
        ApplyEq(null,EventArgs.Empty);
        check(Curve.Settings.Gain==0 && Curve.Settings.Shaped,"Manual zero holds through a boost");
        EqTrim.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        check(TrimPanel.Detail.Text.Contains("may distort"),"Warn when manual gain exceeds the recommendation");
        TrimPanel.Auto.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        TrimPanel.Close(true);
        check(Curve.Preamp==null && Curve.Settings.Gain==-3,"Auto takes back only the boost past 3 dB");
        LoadTestCurve("Quiet");
        check(Curve.Preamp==-5.5 && Curve.Bands.SequenceEqual(flat),"Named curve restores the saved preamp");
        EqPreset("Flat");
        check(Curve.Preamp==null && link?.Enabled!=true,"Built-in Flat restores automatic unity");
    }
    void TestAutoVolume(Action<bool,string> check,string root)
    {
        static Bell[] One(double db)=>[new(1000,db,1)];
        double last=0;
        for(double db=-12;db<=12;db+=.25)
        {
            double now=Equalizer.Trim(One(db)),most=Math.Max(0,db-3);
            if(double.IsNegative(now) && now==0 || now>last || last-now>.31 || -now<most-1e-9 || -now>most+.11)
                throw new Exception($"Automatic volume {now} for {db} dB");
            last=now;
        }
        check(Equalizer.Trim(One(3))==0 && Equalizer.Trim(One(6))==-3 && Equalizer.Trim(Enumerable.Repeat(One(3)[0],3).ToArray()) is >=-6.1 and <=-6,
            "Automatic volume ignores the first 3 dB and counts overlapping boosts");
        var boost=One(6);
        // The engine has a limiter, so Auto is 0 there. A volume an older version worked out is still Auto.
        check(BitConverter.ToDouble(NativeProfile.Encode(new(boost)),8)==0 &&
            new double?[]{null,-6.3,-3}.All(old=>NativeProfile.Decode(NativeProfile.Encode(new(boost,old))).Preamp==null) &&
            NativeProfile.Decode(NativeProfile.Encode(new(boost,-4))).Preamp==-4,"Native curves leave the volume alone and older ones open in Auto");
        string path=Path.Combine(root,"volume.txt"),bands=System.Text.Json.JsonSerializer.Serialize(boost);
        const string filter="Filter: ON PK Fc 1000 Hz Gain 6 dB Q 1\r\n";
        File.WriteAllText(path,ApoLink.Original+"# Phase EQ "+bands+"\r\nPreamp: -6.3 dB\r\n"+filter);
        var (original,kept)=(link,curves);
        string folder=Directory.CreateDirectory(Path.Combine(root,"volume")).FullName;
        foreach(var old in Directory.GetFiles(folder))File.Delete(old);
        try
        {
            var output=new ApoLink(path);link=output;
            StartEditor(new EqLibrary(folder),output.Read(),true);
            // This is the form the older player accepts: the volume written out as a chosen one.
            check(Curve.Preamp==null && !output.Outdated && File.ReadAllText(path)==ApoLink.Original+
                "# Phase EQ {\"Bands\":"+bands+",\"Preamp\":-3}\r\nPreamp: -3.0 dB\r\n"+filter,
                "An older automatic curve opens at the new volume in a form the player can read");
            check(new ApoLink(path).Read() is {Preamp:null},"The new automatic curve reopens in Auto");
            Curve.SetPreamp(-3);ApplyEq(null,EventArgs.Empty);SaveEqDraft();
            StartEditor(curves,new ApoLink(path).Read(),true);
            check(Curve.Preamp==-3,"A chosen volume equal to Auto stays chosen");
            File.WriteAllText(path,ApoLink.Original+"# Phase EQ "+bands+"\r\nPreamp: -5.0 dB\r\n"+filter);
            bool refused=false;
            try{new ApoLink(path).Read();}catch(IOException){refused=true;}
            check(refused,"A volume from neither rule is still refused");
        }
        finally{link=original;StartEditor(kept,null,false);}
    }
    void TestComparison(Action<bool,string> check,string root)
    {
        var original=link;
        string path=Path.Combine(root,"compare.txt");
        File.WriteAllText(path,ApoLink.Original);
        var output=new ApoLink(path);
        link=output;
        StartEditor(curves,output.Read(),false);
        Curve.Load([new Bell(1000,-3,1)]);
        ApplyEq(null,EventArgs.Empty);
        SaveTestCurve("Reference");
        void Select(Button button)=>button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Select(SideB);
        check(isB && Curve.Current?.Db==-3 && savedCurve==null,"First B copies A without taking its save name");
        Curve.ReplaceSelected(new Bell(1000,-9,1));
        // Switch before the coalescing timer fires. Keep the pending edit in B only.
        for(int i=0;i<12;i++)
        {
            Select(i%2==0?SideA:SideB);
            var want=i%2==0?-3:-9;
            if(Curve.Current?.Db!=want || output.Read()?.Bands.Single().Db!=want ||
               !File.ReadAllText(path).Contains($"Gain {want} dB") || eqTimer.IsEnabled)
                throw new Exception("Unexpected curve after a rapid switch");
        }
        check(isB && curves.Read()["Reference"].Bands.Single().Db==-3,"A/B changes reach the APO file and preserve the saved reference");
        ToggleEq(this,new());
        Select(SideA);
        Curve.SetPreamp(-1);
        ApplyEq(null,EventArgs.Empty);
        Select(SideB);
        check(bypassed && output.Read()==null,"Switching and editing preserve bypass");
        SaveEqDraft();
        StartEditor(curves,output.Read(),true);
        check(isB && bypassed && Curve.Current?.Db==-9,"Reopen remembers B and bypass");
        Select(SideA);
        check(Curve.Preamp==-1 && curveName=="Reference" && Bar.EqChange.Text=="Unsaved","Reopen retains A's named draft and independent preamp");
        ToggleEq(this,new());
        check(output.Read()?.Preamp==-1,"Resume applies only the selected draft");
        TestBusyOutput(check,output,path);
        File.WriteAllText(path,ApoLink.Original);
        Select(SideB);
        check(!isB && Curve.Current?.Db==-3 && other?.Current.Bands.Single().Db==-9 &&
            link==null && rejectedAt=="A" && File.ReadAllText(path)==ApoLink.Original,
            "Rejected A/B change keeps both drafts and the last confirmed selection");
        link=original;
        StartEditor(curves,null,false);
    }
    // Equalizer APO can still be reading the last edit when the next one lands.
    // An open reader blocks the replacement without changing the file.
    void TestBusyOutput(Action<bool,string> check,ApoLink output,string path)
    {
        FileStream Reader()=>File.Open(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite);
        string[] Stages()=>Directory.GetFiles(Path.GetDirectoryName(path)!,Path.GetFileName(path)+".*.tmp");
        bool Clean()=>Stages().Length==0;
        foreach(var old in Stages())File.Delete(old); // A previous failed run must not decide this one.
        void Tick()=>ApplyEq(eqTimer,EventArgs.Empty);
        var applied=File.ReadAllText(path);
        using(Reader())
        {
            Curve.ReplaceSelected(new Bell(1000,-5,1));
            Tick();
            check(link==output && rejectedAt==null && eqTimer.IsEnabled && File.ReadAllText(path)==applied &&
                EqDetail.Text.StartsWith("Waiting") && Clean(),"A busy output keeps the connection, the edit and no temporary file");
            CompareEq(SideB,new());
            check(!isB && link==output && eqTimer.IsEnabled && Curve.Current?.Db==-5 && File.ReadAllText(path)==applied,
                "A switch that stays blocked keeps the current side and its pending edit");
        }
        Tick();
        check(output.Read()?.Bands.Single().Db==-5 && !eqTimer.IsEnabled && !EqDetail.Text.StartsWith("Waiting") && Clean(),
            "The retry writes the latest edit once the reader closes");
        var brief=Reader();
        var release=Task.Run(async ()=>{await Task.Delay(80);brief.Dispose();});
        CompareEq(SideB,new());
        release.GetAwaiter().GetResult();
        check(isB && output.Read()?.Bands.Single().Db==-9 && Clean(),"A switch waits for a brief reader");
        CompareEq(SideA,new());
        using(Reader())
        {
            Curve.ReplaceSelected(new Bell(1000,-3,1));
            for(int i=0;i<100 && link!=null;i++)Tick();
            check(link==null && rejectedAt=="A" && !eqTimer.IsEnabled && Clean(),"A permanently blocked output is reported, not retried forever");
        }
        link=output;
        check(WriteEq(Curve.Settings) && output.Read()?.Bands.Single().Db==-3,"Reconnect after a blocked output");
    }
    void TestCurveLibrary(Action<bool,string> check)
    {
        if(!EqOffline)throw new InvalidOperationException();
        string root=Directory.CreateDirectory(Path.Combine(AppContext.BaseDirectory,"eq-test-data")).FullName;
        string legacy=Directory.CreateDirectory(Path.Combine(root,"legacy")).FullName;
        var warm=Equalizer.Preset("Warm");
        string favorite=Directory.CreateDirectory(Path.Combine(root,"favorite")).FullName;
        Local.WriteFile(Path.Combine(favorite,"eq-favorite"),warm);
        check(new EqLibrary(favorite).Read()["My curve"].Bands.SequenceEqual(warm),"Read previous favourite");
        Local.WriteFile(Path.Combine(legacy,"eq-curves"),new Dictionary<string,Bell[]>{{"Old",warm}});
        Local.WriteFile(Path.Combine(legacy,"eq-session"),new{Bands=warm,Name="Old",Saved=warm});
        var prior=new EqLibrary(legacy);
        check(prior.Read()["Old"].Same(new(warm)) && prior.Restore()?.Current.Same(new(warm))==true,
            "Older saves and drafts retain their bands and automatic gain");
        string file=Path.Combine(root,"eq-curves");
        Local.WriteFile(file,new Dictionary<string,Bell[]>());
        curves=new EqLibrary(root);
        ResetPreset("Flat");ApplyEq(null,EventArgs.Empty);
        var flat=Curve.Bands;
        Curve.Measure(new Size(480,180));Curve.Arrange(new Rect(0,0,480,180));
        Curve.Pick(new Point(80,20));
        check(Curve.Selected==0 && Curve.Bands.SequenceEqual(flat) && !eqTimer.IsEnabled && curves.Read().Count==0,
            "Click only selects a band");
        SaveTestCurve("Desk");
        SaveEqDraft();
        var before=File.ReadAllBytes(file);
        for(int i=0;i<40;i++)Curve.Pick(new Point(46+i*10,20+i%3*42));
        // Opening the save dialog may have laid out the graph at the host window's width.
        var center=new Point(43+(Curve.ActualWidth-65)*Math.Log10(50)/3,15+(Curve.ActualHeight-45)/2);
        check(Curve.Pick(center) && Curve.Selected==5,"Hit the 1 kHz handle after the menu closes");
        SaveEqDraft();
        check(Curve.Bands.SequenceEqual(flat) && !eqTimer.IsEnabled &&
            !draftChanged && Bar.EqProfile.Text=="Desk" && Bar.EqChange.Text=="Saved" && File.ReadAllBytes(file).SequenceEqual(before),
            "Graph and handle clicks keep the saved curve unchanged");
        TestBandMenu(center,check);
        for(int i=0;i<8;i++)AddEqBand(this,new());
        FillEqMenu(Curve.ContextMenu!,new Point(88,20));
        check(!((MenuItem)Curve.ContextMenu!.Items[0]).IsEnabled,"Menu enforces the band limit");
        check(Curve.Bands.Length==Equalizer.MaxBands && !EqAdd.IsEnabled && Equalizer.At(Curve.Bands,1000)==0,
            "Explicit additions are neutral and bounded");
        Curve.ReplaceSelected(new Bell(1250,-3,.8));
        var edited=Curve.Bands;
        check(Bar.EqChange.Text=="Unsaved" && curves.Read()["Desk"].Bands.SequenceEqual(flat),"Edits leave named curves untouched");
        SaveTestCurve("Studio");
        curves=new EqLibrary(root);
        LoadTestCurve("Desk");
        check(Curve.Bands.SequenceEqual(flat),"Load saved flat curve from disk");
        LoadTestCurve("Studio");
        check(Curve.Bands.SequenceEqual(edited) && curves.Read().Count==2,"Independent named curves survive reopen");
        Curve.ReplaceSelected(new Bell(1250,-5,.8));
        var changed=Curve.Bands;
        Bar.SaveCurve.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        check(Shelf.Visibility!=Visibility.Visible && Bar.EqChange.Text=="Saved" && curves.Read().Count==2 &&
            curves.Read()["Studio"].Bands.SequenceEqual(changed),"Save updates the loaded curve in place");
        SaveEqDraft();
        StartEditor(new EqLibrary(root),null,true);
        check(Bar.EqProfile.Text=="Studio" && Bar.EqChange.Text=="Saved" && Curve.Bands.SequenceEqual(changed),
            "Closing and reopening restores the saved name and all bands");
        Curve.ReplaceSelected(new Bell(6000,2,.5));
        var unsaved=Curve.Bands;
        SaveEqDraft();
        StartEditor(new EqLibrary(root),null,true);
        check(Bar.EqChange.Text=="Unsaved" && Bar.EqProfile.Text=="Studio" && Curve.Bands.SequenceEqual(unsaved)
            && curves.Read()["Studio"].Bands.SequenceEqual(changed),"Unsaved draft reopens separately from saved settings");
        new EqLibrary(root).Save("Studio",new(edited),new(changed));
        EqSave(this,new());
        check(Bar.EqChange.Text=="Unsaved" && curves.Read()["Studio"].Bands.SequenceEqual(edited),"Quick save protects the other editor’s newer version");
        EqSaveAs(this,new());
        check(Shelf.CurveName.Text.Length==0,"Save As asks for a new name");
        Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        StartEditor(new EqLibrary(root),new(warm),true);
        check(curveName=="" && Curve.Bands.SequenceEqual(warm),"External output wins over unrelated draft");
        ResetPreset("Warm");
        EqSave(this,new());Shelf.CurveName.Text="desk";
        Shelf.Confirm.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        check(Shelf.Visibility==Visibility.Visible && curves.Read()["Desk"].Bands.SequenceEqual(flat),"Replacement requires confirmation");
        Shelf.Confirm.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        check(curves.Read()["Desk"].Bands.SequenceEqual(warm) && curves.Read().Count==2,"Confirmed replacement");
        bool stale=false;
        try{curves.Save("Desk",new(edited),new(flat));}catch(InvalidOperationException){stale=true;}
        check(stale && curves.Read()["Desk"].Bands.SequenceEqual(warm),"Reject stale overwrite across editors");
        SaveTestCurve("Flat");
        Bar.EqRecall.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        check(Shelf.BuiltIn.Children.Count==4 && Shelf.Choices.Children.Count==3 && Curve.Bands.SequenceEqual(warm),
            "Opening the dropdown separates presets from saves without applying anything");
        Shelf.CloseButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        ChooseTestPreset("Flat");
        check(Bar.EqChange.Text=="Preset" && Curve.Bands.SequenceEqual(flat),"Built-in Flat remains distinct from a save named Flat");
        LoadTestCurve("Flat");
        check(Bar.EqChange.Text=="Saved" && Curve.Bands.SequenceEqual(warm),"Load handles matching preset and saved names");
        ResetPreset("Flat");ApplyEq(null,EventArgs.Empty);
        TestPreamp(check);
        TestAutoVolume(check,root);
        TestComparison(check,root);
    }
}
