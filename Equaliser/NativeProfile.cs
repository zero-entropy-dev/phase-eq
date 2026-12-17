using System.IO;

namespace Phase;

// A port is bound to one output. Its commit includes a fresh readback.
internal sealed class NativeOutput(Action<byte[]> commit):IEqOutput
{
    public bool IsNative=>true;
    public bool Enabled {get;private set;}

    // The guest must start flat or match the exact last saved selection.
    // A null next value is a read-only check, not a bypass request.
    internal static NativeOutput Connect(EqDraft? draft,Action<byte[],byte[]?> exchange)
    {
        var active=draft is {Bypassed:false,Current.Shaped:true}?draft.Current:null;
        byte[] expected=NativeProfile.Encode(active??new([]));
        exchange(expected,null);
        return new NativeOutput(next=>{
            exchange(expected,next);
            expected=next;
        }){Enabled=active!=null};
    }
    public void Apply(EqSettings? settings)
    {
        bool active=settings?.Shaped==true;
        commit(NativeProfile.Encode(active?settings!:new([])));
        Enabled=active;
    }
}
