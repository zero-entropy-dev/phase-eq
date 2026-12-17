using System.IO;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace Phase;

public readonly record struct Bell(double Hz,double Db,double Q)
{
    public Bell Clamp()=>new(Math.Clamp(Hz,20,20000),Math.Clamp(Db,-12,12),Math.Clamp(Q,.25,10));
    // Peaking biquad magnitude after the bilinear transform. Evaluate the
    // cascade in dB so overlapping bands sum exactly, including at the handles.
    public double Response(double f,int rate=48000)
    {
        double ratio=Math.Tan(Math.PI*f/rate)/Math.Tan(Math.PI*Hz/rate);
        double x=Q*(ratio-1/ratio), gain=Math.Pow(10,Db/20);
        return 10*Math.Log10((x*x+gain)/(x*x+1/gain));
    }
}
// Null preamp tracks the curve. A manual value is absolute, including 0 dB.
[JsonConverter(typeof(EqSettingsConverter))]
internal sealed record EqSettings(Bell[] Bands,double? Preamp=null)
{
    internal bool Valid=>Equalizer.Valid(Bands) && Preamp is null or >=-24 and <=6;
    internal bool Shaped=>(Preamp??0)!=0 || Bands.Any(b=>b.Db!=0);
    internal double Gain=>Preamp??Equalizer.Trim(Bands);
    internal bool Same(EqSettings? other)=>other!=null && Preamp==other.Preamp && Bands.SequenceEqual(other.Bands);
}

// Keep legacy automatic profiles byte-compatible, including the managed APO header.
internal sealed class EqSettingsConverter:JsonConverter<EqSettings>
{
    sealed record Manual(Bell[] Bands,double Preamp);
    public override EqSettings Read(ref Utf8JsonReader reader,Type type,JsonSerializerOptions options)
    {
        EqSettings value;
        if(reader.TokenType==JsonTokenType.StartArray)value=new(JsonSerializer.Deserialize<Bell[]>(ref reader,options)!);
        else
        {
            var item=JsonSerializer.Deserialize<Manual>(ref reader,options)??throw new JsonException();
            value=new(item.Bands,item.Preamp);
        }
        return value.Valid?value:throw new JsonException("Invalid EQ settings");
    }
    public override void Write(Utf8JsonWriter writer,EqSettings value,JsonSerializerOptions options)
    {
        if(!value.Valid)throw new JsonException("Invalid EQ settings");
        if(value.Preamp is {} db)JsonSerializer.Serialize(writer,new Manual(value.Bands,db),options);
        else JsonSerializer.Serialize(writer,value.Bands,options);
    }
}

internal static class Equalizer
{
    internal const int MaxBands=16;
    internal static readonly double[] Centers=[31.5,63,125,250,500,1000,2000,4000,8000,16000];
    internal static bool Valid(Bell[]? bands)=>bands!=null && bands.Length<=MaxBands &&
        bands.All(b=>b==b.Clamp() && double.IsFinite(b.Hz+b.Db+b.Q));
    internal static Bell[] Preset(string name)=>name switch {
        "Flat"=>Centers.Select(hz=>new Bell(hz,0,1)).ToArray(),
        "Warm"=>[new(95,3.5,.68),new(380,-1.5,1),new(3400,-1,.75)],
        "Clarity"=>[new(260,-2,.8),new(2300,2,.85),new(8500,2.5,.8)],
        "Electronic"=>[new(60,4,.75),new(320,-2,1),new(3200,1,.9),new(10500,3,.6)],
        _=>[]};
    internal static double At(IReadOnlyList<Bell> bands,double f,int skip=-1,int rate=48000)
    {
        double db=0;
        for(int i=0;i<bands.Count;i++)if(i!=skip)db+=bands[i].Response(f,rate);
        return db;
    }
    internal static double Trim(IReadOnlyList<Bell> bands)
    {
        double peak=0;
        if(!bands.Any(b=>b.Db>0))return 0;
        foreach(int rate in new[]{44100,48000,96000})
        {
            foreach(var b in bands)peak=Math.Max(peak,At(bands,b.Hz,-1,rate));
            for(int i=0;i<=512;i++)
                peak=Math.Max(peak,At(bands,20*Math.Pow(1000,i/512d),-1,rate));
        }
        return peak>0?-Math.Ceiling(10*peak+3)/10:0;
    }
    internal static string Filters(EqSettings settings)
    {
        var lines=new StringBuilder();
        lines.AppendLine(FormattableString.Invariant($"Preamp: {settings.Gain:0.0} dB"));
        foreach(var b in settings.Bands)
            lines.AppendLine(FormattableString.Invariant($"Filter: ON PK Fc {b.Hz:0.##} Hz Gain {b.Db:0.##} dB Q {b.Q:0.###}"));
        return lines.ToString();
    }
}

internal interface IEqOutput
{
    bool IsNative=>false;
    string? Describe(string side,bool bypassed)=>null;
    bool Enabled {get;}
    void Apply(EqSettings? settings);
}

// Nothing was written and the prior selection still applies. Safe to retry.
internal sealed class OutputBusyException(Exception cause):IOException("EQ output busy",cause);

// Only manage the single Peace include layout. Refuse unknown configurations,
// including changes by another editor while this panel is open.
internal sealed class ApoLink(string path):IEqOutput
{
    internal const string Original="Include: peace.txt\r\n";
    const string Header=Original+"# Phase EQ ";
    string expected=Original;
    public bool Enabled=>expected!=Original;
    static string Config(EqSettings settings)=>Header+JsonSerializer.Serialize(settings)+"\r\n"+Equalizer.Filters(settings);
    public EqSettings? Read()
    {
        var text=Encoding.UTF8.GetString(File.ReadAllBytes(path));
        EqSettings? settings=null;
        if(text!=Original)
        {
            if(!text.StartsWith(Header,StringComparison.Ordinal))throw new IOException("Unrecognized APO configuration");
            settings=JsonSerializer.Deserialize<EqSettings>(text[Header.Length..].Split('\r')[0]);
            if(settings==null || text!=Config(settings))
                throw new IOException("Edited APO configuration");
        }
        expected=text;
        return settings;
    }
    public void Apply(EqSettings? settings)
    {
        var next=settings==null?Original:Config(settings);
        var prior=Encoding.UTF8.GetBytes(expected);
        if(!Current().SequenceEqual(prior))throw new IOException("APO configuration changed");
        if(next==expected)return;
        string stage=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try
        {
            using(var output=new FileStream(stage,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                output.Write(Encoding.UTF8.GetBytes(next));
            if(!Current().SequenceEqual(prior))throw new IOException("APO configuration changed");
            // Windows reports an open reader on the target as access denied.
            try{File.Move(stage,path,true);}
            catch(Exception e) when(e is UnauthorizedAccessException || InUse(e)){throw new OutputBusyException(e);}
            expected=next;
        }
        finally
        {
            // Already gone after a successful move. Never mask the original failure.
            try{File.Delete(stage);}catch(Exception e) when(e is IOException or UnauthorizedAccessException){ }
        }
    }
    byte[] Current()
    {
        try{return File.ReadAllBytes(path);}
        catch(IOException e) when(InUse(e)){throw new OutputBusyException(e);}
    }
    // ERROR_SHARING_VIOLATION and ERROR_LOCK_VIOLATION.
    static bool InUse(Exception e)=>e is IOException && (e.HResult&0xffff) is 32 or 33;
}
