using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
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
        writer.Write(settings.Gain);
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
        // The payload holds the final gain. Matching the automatic value means automatic.
        var settings=new EqSettings(bands,gain==Equalizer.Trim(bands)?null:gain);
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

internal record OutputRow(string Name,bool Default,bool Editing,bool Attached)
{
    public string Status=>string.Join(" · ",new[]{
        Default?"Windows default":null, Editing?"Editing":null,
        Attached?"Phase attached":"No Phase engine"
    }.OfType<string>());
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
    internal EqHealth Health {get;private set;}
    internal string? Elsewhere {get;private set;}
    internal string Name=>name;
    internal string Id=>id;
    internal static OutputRow Describe(string id,string name,string? current,string? editing,bool attached)=>
        new(name,string.Equals(id,current,StringComparison.OrdinalIgnoreCase),
            string.Equals(id,editing,StringComparison.OrdinalIgnoreCase),attached);

    // Enumerate only on demand. Registry state can lag after a device reconnects.
    internal static OutputRow[] Outputs(string? editing)
    {
        var all=(IMMDeviceEnumerator)new MMDeviceEnumerator();
        IMMDeviceCollection? devices=null;
        try
        {
            var current=Default();
            devices=all.EnumAudioEndpoints(0,1); // active playback devices
            var rows=new List<OutputRow>();
            int count=devices.GetCount();
            for(int i=0;i<count;i++)
            {
                var device=devices.Item(i);
                try
                {
                    string key=device.GetId();
                    rows.Add(Describe(key,DeviceName(device,key),current,editing,Attached(key)));
                }
                finally{Free(device);}
            }
            return rows.OrderByDescending(r=>r.Default).ThenBy(r=>r.Name).ToArray();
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
        return Label(key);
    }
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
    static string? Engine=>Registry.GetValue($@"HKEY_LOCAL_MACHINE\SOFTWARE\Classes\CLSID\{Effect}\InprocServer32",null,null) as string;

    // Only the output Windows is playing to now, and only while Phase holds its
    // stream slot. Other outputs keep using Equalizer APO.
    internal static WindowsOutput? Find()
    {
        try
        {
            if(Engine is not {} engine || Default() is not {} id || !Attached(id))return null;
            return new(()=>Open(id),id,Label(id),engine);
        }
        catch(Exception e) when(e is COMException or IOException or UnauthorizedAccessException or System.Security.SecurityException){return null;}
    }
    internal string Drafts=>Directory.CreateDirectory(Path.Combine(Local.Root,"Outputs",id[Prefix.Length..].Trim('{','}'))).FullName;
    static bool Attached(string id)=>id.StartsWith(Prefix,StringComparison.Ordinal) && string.Equals(
        Registry.GetValue($@"HKEY_LOCAL_MACHINE\{Render}{id[Prefix.Length..]}\FxProperties","{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},5",null) as string,
        Effect,StringComparison.OrdinalIgnoreCase);
    static string Label(string id)=>Registry.GetValue($@"HKEY_LOCAL_MACHINE\{Render}{id[Prefix.Length..]}\Properties",
        "{a45c254e-df1c-4efd-8020-67d146a850e0},2",null) as string is {Length:>0} text?text:"this output";
    static string? Default()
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
        if(!Enabled)return null;
        return hint is {Valid:true} && NativeProfile.Encode(hint).SequenceEqual(expected!)?hint:NativeProfile.Decode(expected!);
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
        expected=next;Enabled=active;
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
        if(Elsewhere!=null)return $"Edits apply to {name}. Sound is going to {Elsewhere}.";
        if(!Enabled)return bypassed?"Bypassed · Click power to resume.":$"Phase is ready on {name}.";
        return Health switch{
            EqHealth.Running=>$"{side} is playing on {name} · Stays on after closing",
            EqHealth.Idle=>$"{side} is set on {name} · Starts when something plays",
            EqHealth.Waiting=>$"{side} is saved, but Windows is still playing an older curve.",
            EqHealth.SwitchedOff=>$"{side} is saved, but audio enhancements are off for {name} in Windows.",
            EqHealth.NotUsed=>$"{side} is saved, but Windows is playing sound on {name} without Phase.",
            _=>$"{side} is saved on {name} · Can’t confirm Windows is using it"};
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
