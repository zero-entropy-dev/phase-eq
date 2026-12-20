using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using Microsoft.Win32;

namespace Phase;

// Windows property payload. Independent of CLR layout, locale and text rounding.
internal static class NativeProfile
{
    internal static byte[] Encode(EqSettings settings)
    {
        if(!settings.Valid)throw new ArgumentException("Invalid EQ curve",nameof(settings));
        var bands=settings.Bands;
        using var data=new MemoryStream(16+24*bands.Length);
        using var writer=new BinaryWriter(data);
        writer.Write("PEQ1"u8);
        writer.Write(bands.Length);
        // The engine's limiter catches what would distort, so Auto is simply 0 here.
        writer.Write(settings.Preamp??0);
        foreach(var b in bands){writer.Write(b.Hz);writer.Write(b.Db);writer.Write(b.Q);}
        return data.ToArray();
    }
    internal static EqSettings Decode(byte[] data)
    {
        if(data.Length<16 || !data.AsSpan(0,4).SequenceEqual("PEQ1"u8))throw new InvalidDataException("Unknown EQ curve");
        int count=BitConverter.ToInt32(data,4);
        if(count is <0 or >Equalizer.MaxBands || data.Length!=16+24*count)throw new InvalidDataException("Unknown EQ curve");
        double gain=BitConverter.ToDouble(data,8);
        var bands=Enumerable.Range(0,count).Select(i=>new Bell(BitConverter.ToDouble(data,16+24*i),
            BitConverter.ToDouble(data,24+24*i),BitConverter.ToDouble(data,32+24*i))).ToArray();
        if(!Equalizer.Valid(bands))throw new InvalidDataException("Unknown EQ curve");
        // The payload holds the final gain. Zero, or a value that an older version
        // worked out by itself, means automatic.
        var settings=new EqSettings(bands,gain==0 || gain==Equalizer.Trim(bands) || gain==Equalizer.FullTrim(bands)?null:gain);
        return settings.Valid?settings:throw new InvalidDataException("Unknown EQ curve");
    }
    // FNV-1a, as the engine reports it.
    internal static ulong Fingerprint(byte[] data)
    {
        ulong hash=0xcbf29ce484222325;
        foreach(byte b in data)hash=unchecked((hash^b)*0x100000001b3);
        return hash;
    }
}

internal enum EqHealth{Unknown,Idle,Running,Waiting,SwitchedOff,NotUsed,Lost}

internal record OutputRow(string Id,string Name,bool Default,bool Editing,bool Attached,bool Movable=false)
{
    public string ActionName=>Editing?$"{Name}, selected":Name;
    public string Status=>string.Join(" · ",new[]{
        Attached?"Phase is on this one":"Phase is not on this one",
        Default?"Windows plays here":null, Editing?"Open in this window":null
    }.OfType<string>());
}

// Puts Phase on every output once, with the script kept beside the engine, where only
// administrators can change it. After that, switching outputs needs no setup.
// Tests replace every step that touches Windows.
internal class OutputSetup
{
    static string PowerShell=>Path.Combine(Environment.SystemDirectory,@"WindowsPowerShell\v1.0\powershell.exe");
    internal virtual bool On(string id)=>WindowsOutput.Attached(id);
    internal virtual string? Playing()=>WindowsOutput.Default();
    internal virtual WindowsOutput? Open(string id)=>WindowsOutput.Find(id) is {} found && found.Id==id?found:null;
    internal virtual EqLibrary Library(WindowsOutput output)=>new(Local.Root,output.Drafts);
    internal virtual bool Confirm(Window owner,string text)=>MessageBox.Show(owner,text,"Phase EQ",
        MessageBoxButton.OKCancel,MessageBoxImage.Question)==MessageBoxResult.OK;

    // Ask before anyone sees a permission prompt. This only reads.
    internal virtual async Task<string?> Refusal(string id)
    {
        if(WindowsOutput.Adder is not {} script)return "Phase’s setup on this PC needs an update first.";
        var start=new ProcessStartInfo(PowerShell){UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardOutput=true,StandardOutputEncoding=System.Text.Encoding.UTF8};
        // Started from PowerShell 7, the older one would inherit modules it cannot load.
        start.Environment.Remove("PSModulePath");
        foreach(var part in new[]{"-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass","-Command",
            "[Console]::OutputEncoding=[Text.Encoding]::UTF8;try{$null=& '"+script.Replace("'","''")+
            "' -Stage Plan -Endpoint '"+WindowsOutput.Endpoint(id)+"'}catch{$_.Exception.Message;exit 3}"})start.ArgumentList.Add(part);
        using var plan=Process.Start(start)!;
        string text=(await plan.StandardOutput.ReadToEndAsync()).Trim();
        await plan.WaitForExitAsync();
        return plan.ExitCode switch{0=>null,3 when text.Length>0=>text,_=>"Couldn’t check this device."};
    }
    // False only when the permission prompt was declined.
    internal virtual async Task<bool> Add(string id)=>
        await Elevate(WindowsOutput.Adder!,$"-Stage Add -Endpoint {WindowsOutput.Endpoint(id)} -RestartAudio")!=null;
    internal virtual bool Play(string id)=>WindowsOutput.Play(id);
    internal static async Task<int?> Elevate(string script,string arguments)
    {
        try
        {
            using var run=Process.Start(new ProcessStartInfo(PowerShell,
                $"-NoProfile -ExecutionPolicy Bypass -File \"{script}\" {arguments}")
                {UseShellExecute=true,Verb="runas",WindowStyle=ProcessWindowStyle.Hidden})!;
            await run.WaitForExitAsync();
            return run.ExitCode;
        }
        catch(System.ComponentModel.Win32Exception){return null;}
    }
}

// The Phase engine on one Windows output. Each call opens the output afresh, so
// sleep, a restart of Windows audio or an undo can never leave a stale handle.
// Tests pass their own device and host process.
internal sealed class WindowsOutput(Func<IMMDevice> open,string id,string name,string engine,string? host=null):IEqOutput
{
    const string Effect="{D1407EA2-6804-4A65-99A5-47ED1B2488BC}";
    const string Render=@"SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render\";
    const string Prefix="{0.0.0.00000000}.";
    static readonly byte[] flat=NativeProfile.Encode(new([]));
    static readonly PropertyKey profile=new(new(Effect),2);
    byte[]? expected; // Null until the first edit on a new attachment. Plays flat.
    readonly ulong output=NativeProfile.Fingerprint(System.Text.Encoding.Unicode.GetBytes(id));
    long written;
    int suspect;
    public bool IsNative=>true;
    public bool Enabled {get;private set;}
    public bool Outdated {get;private set;}
    internal EqHealth Health {get;private set;}
    internal string? Elsewhere {get;private set;}
    internal string Name=>name;
    internal string Id=>id;
    internal static OutputRow Describe(string id,string name,string? current,string? editing,bool attached,bool movable=false)=>
        new(id,name,string.Equals(id,current,StringComparison.OrdinalIgnoreCase),
            string.Equals(id,editing,StringComparison.OrdinalIgnoreCase),attached,movable);

    // Enumerate only on demand. Registry state can lag after a device reconnects.
    internal static OutputRow[] Outputs(string? editing)
    {
        var all=(IMMDeviceEnumerator)new MMDeviceEnumerator();
        IMMDeviceCollection? devices=null;
        try
        {
            var current=Default();
            bool movable=Adder!=null;
            devices=all.EnumAudioEndpoints(0,1); // active playback devices
            var rows=new List<OutputRow>();
            int count=devices.GetCount();
            for(int i=0;i<count;i++)
            {
                var device=devices.Item(i);
                try
                {
                    string key=device.GetId();
                    rows.Add(Describe(key,DeviceName(device,key),current,editing,Attached(key),movable));
                }
                finally{Free(device);}
            }
            // Drop the driver's name unless two devices need it to tell them apart.
            return rows.Select(r=>rows.Count(o=>Short(o.Name)==Short(r.Name))==1?r with {Name=Short(r.Name)}:r)
                .OrderByDescending(r=>r.Default).ThenBy(r=>r.Name).ToArray();
        }
        finally{Free(devices);Free(all);}
    }
    static string DeviceName(IMMDevice device,string key)
    {
        IPropertyStore? properties=null;
        PropVariant value=default;
        try
        {
            properties=device.OpenPropertyStore(0);
            properties.GetValue(new PropertyKey(new("A45C254E-DF1C-4EFD-8020-67D146A850E0"),14),out value);
            if(value.Type==31 && Marshal.PtrToStringUni(value.Pointer) is {Length:>0} text)return text;
        }
        catch(COMException){ /* Some drivers only supply the short label. */ }
        finally{PropVariantClear(ref value);Free(properties);}
        return Kind(key);
    }
    // "Headphones (WH-1000XM3)" helps. "Speakers (High Definition Audio Device)" does not.
    internal static string Short(string name)=>System.Text.RegularExpressions.Regex.Replace(name,
        @"^(.+?) \(.*\bAudio\b.*\b(Device|Adapter|Controller)\)$","$1");
    // Kept beside the engine by audio/Attach.ps1, where only administrators can change it.
    internal static string? Remover
    {
        get
        {
            string? path=Engine;
            path=path==null?null:Path.Combine(Path.GetDirectoryName(path)!,"Attach.ps1");
            return File.Exists(path)?path:null;
        }
    }
    // Setups made when Phase could hold only one output keep an older script.
    internal static string? Adder
    {
        get
        {
            try{return Remover is {} script && File.ReadAllText(script).Contains("'Add'")?script:null;}
            catch(Exception e) when(e is IOException or UnauthorizedAccessException){return null;}
        }
    }
    internal static string Endpoint(string id)=>Guid.Parse(id[Prefix.Length..]).ToString("B");
    static string? Engine=>Registry.GetValue($@"HKEY_LOCAL_MACHINE\SOFTWARE\Classes\CLSID\{Effect}\InprocServer32",null,null) as string;

    // The output picked in this window, or else the one Windows is playing to now.
    // Only while Phase holds its stream slot. Others keep using Equalizer APO.
    internal static WindowsOutput? Find(string? picked=null)
    {
        try
        {
            if(Engine is not {} engine || (picked!=null && Attached(picked)?picked:Default()) is not {} id || !Attached(id))return null;
            return new(()=>Open(id),id,Label(id),engine);
        }
        catch(Exception e) when(e is COMException or IOException or UnauthorizedAccessException or System.Security.SecurityException){return null;}
    }
    internal string Drafts=>Directory.CreateDirectory(Path.Combine(Local.Root,"Outputs",id[Prefix.Length..].Trim('{','}'))).FullName;
    internal static bool Attached(string id)=>id.StartsWith(Prefix,StringComparison.Ordinal) && string.Equals(
        Registry.GetValue($@"HKEY_LOCAL_MACHINE\{Render}{id[Prefix.Length..]}\FxProperties","{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},5",null) as string,
        Effect,StringComparison.OrdinalIgnoreCase);
    // Ask Windows, as the list does. The stored adapter name of Bluetooth headphones
    // can be the laptop's own sound chip.
    internal static string Label(string id)
    {
        IMMDeviceEnumerator? all=null;IMMDevice? device=null;
        try
        {
            all=(IMMDeviceEnumerator)new MMDeviceEnumerator();
            device=all.GetDevice(id);
            return Short(DeviceName(device,id));
        }
        catch(Exception e) when(e is COMException or ArgumentException or IOException){return Kind(id);}
        finally{Free(device);Free(all);}
    }
    static string Kind(string id)=>Registry.GetValue($@"HKEY_LOCAL_MACHINE\{Render}{id[Prefix.Length..]}\Properties",
        "{a45c254e-df1c-4efd-8020-67d146a850e0},2",null) as string is {Length:>0} text?text:"this device";
    internal static string? Default()
    {
        var all=(IMMDeviceEnumerator)new MMDeviceEnumerator();
        IMMDevice? device=null;
        try
        {
            if(all.GetDefaultAudioEndpoint(0,1,out device)!=0 || device==null)return null;
            return device.GetId();
        }
        finally{Free(device);Free(all);}
    }
    // Make this the device Windows plays to. The calls device (role 2) is left alone.
    // Believe Windows' answer afterwards, not the undocumented call.
    internal static bool Play(string id)
    {
        IPolicyConfig? policy=null;
        try
        {
            policy=(IPolicyConfig)new PolicyConfigClient();
            if(policy.SetDefaultEndpoint(id,0)!=0 || policy.SetDefaultEndpoint(id,1)!=0)return false;
            for(int i=0;i<20;i++)
            {
                if(string.Equals(Default(),id,StringComparison.OrdinalIgnoreCase))return true;
                Thread.Sleep(50);
            }
            return false;
        }
        catch(Exception e) when(e is COMException or InvalidCastException or ArgumentException or IOException){return false;}
        finally{Free(policy);}
    }
    static IMMDevice Open(string id)
    {
        if(!Attached(id))throw new IOException("Phase is no longer on this output");
        var all=(IMMDeviceEnumerator)new MMDeviceEnumerator();
        try
        {
            var device=all.GetDevice(id);
            if(device.GetState()!=1){Free(device);throw new IOException("This output is not connected");}
            return device;
        }
        finally{Free(all);}
    }
    static void Free(object? com){if(com!=null)Marshal.ReleaseComObject(com);}

    // The hint keeps a manual preamp that happens to equal the automatic one.
    internal EqSettings? Read(EqSettings? hint=null)
    {
        var device=open();
        try{expected=Load(device);}finally{Free(device);}
        Enabled=expected!=null && !expected.SequenceEqual(flat);
        Outdated=false;
        if(!Enabled)return null;
        if(hint is {Valid:true} && NativeProfile.Encode(hint).SequenceEqual(expected!))return hint;
        var found=NativeProfile.Decode(expected!);
        Outdated=!NativeProfile.Encode(found).SequenceEqual(expected!);
        return found;
    }
    public void Apply(EqSettings? settings)
    {
        bool active=settings?.Shaped==true;
        var next=active?NativeProfile.Encode(settings!):flat;
        var device=open();
        try
        {
            if(!Same(Load(device),expected))throw new IOException("Another window changed this output");
            Save(device,next);
            // A writer can still see its own cached value. Open the store again.
            if(!Same(Load(device),next))throw new IOException("Windows did not keep the change");
        }
        finally{Free(device);}
        expected=next;Enabled=active;Outdated=false;
        written=Environment.TickCount64;
    }
    static bool Same(byte[]? a,byte[]? b)=>(a??flat).AsSpan().SequenceEqual(b??flat);

    // Compare the settings with what the engine says it is running. Returns true
    // when the answer changed. A saved setting alone never counts as working.
    internal bool Poll()
    {
        var (was,where)=(Health,Elsewhere);
        var seen=Look();
        // Windows delivers an edit a moment later. Other doubts must last two looks.
        if(seen==EqHealth.Waiting && Environment.TickCount64-written<1000)seen=was;
        if((seen is EqHealth.Waiting or EqHealth.NotUsed) && was!=seen && ++suspect<2)seen=was;
        else suspect=0;
        Health=seen;
        return was!=Health || where!=Elsewhere;
    }
    EqHealth Look()
    {
        if(host==null)
        {
            try{if(!Attached(id))return EqHealth.Lost;}catch(Exception){return EqHealth.Unknown;}
            try{Elsewhere=Default() is {} now && now!=id?Label(now):null;}catch(Exception){Elsewhere=null;}
        }
        int off=0,other=0,match=0;
        try
        {
            byte[] report;
            using(var file=new FileStream(engine+".now",FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
            {
                report=new byte[file.Length];
                file.ReadExactly(report);
            }
            // An empty file means Windows has not loaded the engine yet.
            if(report.Length>0)
            {
                if(report.Length<16 || !report.AsSpan(0,4).SequenceEqual("PNOW"u8))return EqHealth.Unknown;
                int count=BitConverter.ToInt32(report,12);
                if(count is <0 or >1024 || report.Length<16+24*count)return EqHealth.Unknown;
                ulong curve=NativeProfile.Fingerprint(expected??flat);
                if(!Alive(BitConverter.ToInt32(report,4)))count=0;
                for(int at=16;at<16+24*count;at+=24)
                {
                    if(BitConverter.ToUInt64(report,at+16)!=output)continue;
                    // Raw streams (3) ask Windows for no effects at all. Skip them.
                    switch(BitConverter.ToInt32(report,at)){
                        case 1:if(BitConverter.ToUInt64(report,at+8)==curve)match++;else other++;break;
                        case 2:off++;break;
                    }
                }
            }
        }
        catch(Exception e) when(e is IOException or UnauthorizedAccessException){return EqHealth.Unknown;}
        if(other>0)return EqHealth.Waiting;
        if(match>0)return EqHealth.Running;
        if(off>0)return EqHealth.SwitchedOff;
        // Sound without the engine means Windows is not using Phase.
        return Sounding()?EqHealth.NotUsed:EqHealth.Idle;
    }
    // The engine cannot report its own crash. Its process going away does.
    bool Alive(int process)
    {
        try{using var p=Process.GetProcessById(process);return p.ProcessName.Equals(host??"audiodg",StringComparison.OrdinalIgnoreCase);}
        catch(Exception e) when(e is ArgumentException or InvalidOperationException){return false;}
    }
    // Ask Windows which apps are playing. The output's level meter read zero
    // during a tone and then rose after it, so it cannot answer this.
    bool Sounding()
    {
        IMMDevice? device=null;object? manager=null;IAudioSessionEnumerator? sessions=null;
        try
        {
            device=open();
            manager=device.Activate(typeof(IAudioSessionManager2).GUID,23,IntPtr.Zero);
            sessions=((IAudioSessionManager2)manager).GetSessionEnumerator();
            for(int i=sessions.GetCount()-1;i>=0;i--)
            {
                var session=sessions.GetSession(i);
                try{if(session.GetState()==1)return true;}finally{Free(session);}
            }
            return false;
        }
        catch(Exception e) when(e is COMException or IOException or ArgumentException or InvalidCastException){return false;}
        finally{Free(sessions);Free(manager);Free(device);}
    }
    public string Describe(string side,bool bypassed)
    {
        if(Elsewhere!=null)return $"You’re changing {name}, but Windows is playing through {Elsewhere}.";
        if(!Enabled)return bypassed?"EQ is off. You’re hearing the original sound.":"No changes yet. You’re hearing the original sound.";
        return Health switch{
            EqHealth.Running=>$"Version {side} is working. It stays on after you close this window.",
            EqHealth.Idle=>$"Version {side} is ready. It starts when something plays.",
            EqHealth.Waiting=>$"Version {side} is saved, but Windows is still playing an older one.",
            EqHealth.SwitchedOff=>$"Version {side} is saved, but audio enhancements are off for {name} in Windows.",
            EqHealth.NotUsed=>$"Version {side} is saved, but {name} is playing without Phase.",
            _=>$"Version {side} is saved, but Phase can’t tell if Windows is using it."};
    }

    static byte[]? Load(IMMDevice device)
    {
        var store=Store(device,0);
        var value=default(PropVariant);
        try
        {
            store.GetValue(profile,out value);
            if(value.Type==0)return null;
            if(value.Type!=65 || value.Size is <16 or >4096 || value.Data==IntPtr.Zero)throw new InvalidDataException("Unknown EQ curve");
            var bytes=new byte[value.Size];
            Marshal.Copy(value.Data,bytes,0,bytes.Length);
            return bytes;
        }
        finally{PropVariantClear(ref value);Free(store);}
    }
    static void Save(IMMDevice device,byte[] bytes)
    {
        var store=Store(device,2);
        var pin=GCHandle.Alloc(bytes,GCHandleType.Pinned);
        try
        {
            var value=new PropVariant{Type=65,Size=bytes.Length,Data=pin.AddrOfPinnedObject()};
            store.SetValue(profile,value);
            store.Commit();
        }
        finally{pin.Free();Free(store);}
    }
    // Phase's own settings on this output, the same store the engine reads.
    static IPropertyStore Store(IMMDevice device,int access)
    {
        var context=GCHandle.Alloc(new Guid(Effect),GCHandleType.Pinned);
        var args=GCHandle.Alloc(new PropVariant{Type=72,Pointer=context.AddrOfPinnedObject()},GCHandleType.Pinned);
        object? stores=null;
        try
        {
            stores=device.Activate(typeof(IAudioSystemEffectsPropertyStore).GUID,1,args.AddrOfPinnedObject());
            return ((IAudioSystemEffectsPropertyStore)stores).OpenUserPropertyStore(access);
        }
        finally{Free(stores);args.Free();context.Free();}
    }
    [DllImport("ole32.dll")] static extern int PropVariantClear(ref PropVariant value);
}

[StructLayout(LayoutKind.Sequential)]
internal readonly struct PropertyKey(Guid format,int id){readonly Guid format=format;readonly int id=id;}
[StructLayout(LayoutKind.Explicit,Size=24)] // 64-bit only, like the engine.
internal struct PropVariant
{
    [FieldOffset(0)] internal ushort Type;
    [FieldOffset(8)] internal int Size;
    [FieldOffset(8)] internal IntPtr Pointer;
    [FieldOffset(16)] internal IntPtr Data;
}
// Declaration order is the binary contract. See mmdeviceapi.h, audiopolicy.h and propsys.h.
[ComImport,Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] internal class MMDeviceEnumerator;
[ComImport,Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IMMDeviceEnumerator
{
    IMMDeviceCollection EnumAudioEndpoints(int flow,int state);
    [PreserveSig] int GetDefaultAudioEndpoint(int flow,int role,out IMMDevice? device);
    IMMDevice GetDevice([MarshalAs(UnmanagedType.LPWStr)] string id);
}
// Undocumented. Windows has no public way to choose the playback device, so audio
// switchers share this one. Only the last method is used. The rest hold its place.
[ComImport,Guid("870AF99C-171D-4F9E-AF0D-E63DF40C2BC9")] internal class PolicyConfigClient;
[ComImport,Guid("F8679F50-850A-41CF-9C72-430F290290C8"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IPolicyConfig
{
    void GetMixFormat();
    void GetDeviceFormat();
    void ResetDeviceFormat();
    void SetDeviceFormat();
    void GetProcessingPeriod();
    void SetProcessingPeriod();
    void GetShareMode();
    void SetShareMode();
    void GetPropertyValue();
    void SetPropertyValue();
    [PreserveSig] int SetDefaultEndpoint([MarshalAs(UnmanagedType.LPWStr)] string id,int role);
}
[ComImport,Guid("0BD7A1BE-7A1A-44DB-8397-CC5392387B5E"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IMMDeviceCollection
{
    int GetCount();
    IMMDevice Item(int index);
}
[ComImport,Guid("D666063F-1587-4E43-81F1-B948E807363F"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IMMDevice
{
    [return:MarshalAs(UnmanagedType.IUnknown)] object Activate(in Guid id,int context,IntPtr args);
    IPropertyStore OpenPropertyStore(int access);
    [return:MarshalAs(UnmanagedType.LPWStr)] string GetId();
    int GetState();
}
[ComImport,Guid("302AE7F9-D7E0-43E4-971B-1F8293613D2A"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IAudioSystemEffectsPropertyStore
{
    IPropertyStore OpenDefaultPropertyStore(int access);
    IPropertyStore OpenUserPropertyStore(int access);
}
[ComImport,Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IPropertyStore
{
    int GetCount();
    PropertyKey GetAt(int index);
    void GetValue(in PropertyKey key,out PropVariant value);
    void SetValue(in PropertyKey key,in PropVariant value);
    void Commit();
}
[ComImport,Guid("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IAudioSessionManager2
{
    void GetAudioSessionControl();
    void GetSimpleAudioVolume();
    IAudioSessionEnumerator GetSessionEnumerator();
}
[ComImport,Guid("E2F5BB11-0570-40CA-ACDD-3AA01277DEE8"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IAudioSessionEnumerator{int GetCount();IAudioSessionControl GetSession(int index);}
[ComImport,Guid("F4B1A599-7266-4319-A8CA-E70ACB11E8CD"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
internal interface IAudioSessionControl{int GetState();}
