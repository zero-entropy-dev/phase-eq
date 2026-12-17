using System.IO;
using System.Text.Json.Serialization;

namespace Phase;

internal sealed record EqSlot(EqSettings Current,string Name,EqSettings? Saved,int Selected);
internal sealed record EqDraft([property:JsonPropertyName("Bands")] EqSettings Current,string Name,EqSettings? Saved,
    EqSlot? Other=null,bool IsB=false,bool Bypassed=false,int Selected=-1);

// Both apps share the same encrypted library. Read again under the writer lock
// so that saving from one window cannot discard another window's newer edit.
// An output on the Phase engine keeps its own draft and shares the saved curves.
internal sealed class EqLibrary(string root,string? drafts=null)
{
    string PathFor(string key)=>Path.Combine(root,key);
    string Session=>Path.Combine(drafts??root,"eq-session");
    internal EqDraft? Restore()
    {
        try
        {
            var draft=Local.ReadFile<EqDraft>(Session);
            if(draft?.Current!=null)return draft;
        }
        catch(FileNotFoundException){ }
        if(drafts!=null)return null;
        try
        {
            var old=Local.ReadFile<Bell[]>(PathFor("eq"));
            if(old is {Length:>0} && Equalizer.Valid(old))return new(new(old),"",null);
        }
        catch(FileNotFoundException){ }
        return null;
    }
    internal void Remember(EqDraft draft)
    {
        using var writer=Lock();
        Local.WriteFile(Session,draft);
    }
    FileStream Lock()=>File.Open(PathFor("eq-curves.lock"),FileMode.OpenOrCreate,FileAccess.Write,FileShare.None);
    internal Dictionary<string,EqSettings> Read()
    {
        var curves=new Dictionary<string,EqSettings>(StringComparer.OrdinalIgnoreCase);
        try
        {
            var saved=Local.ReadFile<Dictionary<string,EqSettings>>(PathFor("eq-curves"))??throw new InvalidDataException();
            foreach(var (name,settings) in saved)
            {
                if(string.IsNullOrWhiteSpace(name) || settings==null)throw new InvalidDataException();
                curves.Add(name,settings);
            }
        }
        catch(FileNotFoundException)
        {
            try
            {
                var old=Local.ReadFile<Bell[]>(PathFor("eq-favorite"));
                if(!Equalizer.Valid(old))throw new InvalidDataException();
                curves.Add("My curve",new(old!));
            }
            catch(FileNotFoundException){ }
        }
        return curves;
    }
    internal void Save(string name,EqSettings settings,EqSettings? expected)
    {
        if(string.IsNullOrWhiteSpace(name) || !settings.Valid)throw new ArgumentException();
        using var writer=Lock();
        var curves=Read();
        if(curves.TryGetValue(name,out var previous)?expected==null || !previous.Same(expected):expected!=null)
            throw new InvalidOperationException("Curve changed elsewhere. Reload it or use Save As.");
        if(previous!=null && previous.Same(settings))return;
        curves[name]=settings;
        Local.WriteFile(PathFor("eq-curves"),curves);
    }
}
