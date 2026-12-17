using System.IO;
using System.Security.Cryptography;
using System.Text.Json;

namespace Phase;

static class Local
{
    static readonly Lazy<string> Folder=new(()=>Directory.CreateDirectory(Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Phase")).FullName);
    internal static string Root=>Folder.Value;
    public static T? Load<T>(string key)
    {
        try { return ReadFile<T>(Path.Combine(Root,key)); }
        catch (Exception e) when (e is IOException or JsonException or CryptographicException) { return default; }
    }
    internal static T? ReadFile<T>(string path)=>JsonSerializer.Deserialize<T>(ProtectedData.Unprotect(
        File.ReadAllBytes(path),null,DataProtectionScope.CurrentUser));
    public static void Save<T>(string key,T value)=>WriteFile(Path.Combine(Root,key),value);
    internal static void WriteFile<T>(string path,T value)
    {
        File.WriteAllBytes(path+".tmp",ProtectedData.Protect(JsonSerializer.SerializeToUtf8Bytes(value),
            null,DataProtectionScope.CurrentUser));
        File.Move(path+".tmp",path,true);
    }
}
