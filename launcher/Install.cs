using System;
using System.IO;
using System.Collections.Generic;
using System.Text;
using System.Text.RegularExpressions;
using System.Security.Cryptography;
using System.Reflection;
using Microsoft.Win32;

namespace EidolonVR {
internal sealed partial class Install {
    internal readonly string Root, Game, Bin;
    const string Marker = ".eidolonvr-489887";
    const string Owner = "EidolonVR private UDK installation 1";
    const string Exe = "Binaries/Win32/UDK.exe";
    static readonly Encoding Latin = Encoding.GetEncoding(28591);
    internal static readonly StringComparison Ignore = StringComparison.OrdinalIgnoreCase;

    internal Install(string folder) {
        Root = Path.GetFullPath(folder).TrimEnd('\\');
        if (Root.Length < 3 || Root[1]!=':' || Root.Length>135 ||
            new DriveInfo(Path.GetPathRoot(Root)).DriveType!=DriveType.Fixed ||
            Regex.IsMatch(Root, @"\\steamapps(\\|$)",RegexOptions.IgnoreCase))
            throw new Problem("Check the installation","Extract EidolonVR to a short writable local path outside Steam, for example C:\\Games\\EidolonVR.");
        Game = Path.Combine(Root,"Game");
        Bin = Path.Combine(Game,"Binaries","Win32");
        Plain(Root);
    }
    // Refuse redirects in either tree, including parent junctions.
    internal static void Plain(string path) {
        for(string p=Path.GetFullPath(path);p!=null;p=Path.GetDirectoryName(p)){
            try {
                if((File.GetAttributes(p)&FileAttributes.ReparsePoint)!=0)
                    throw new Problem("Check the installation","Use a folder without links or junctions: "+p);
            } catch(FileNotFoundException){} catch(DirectoryNotFoundException){}
        }
    }
    internal static string Hash(string path){
        using(var f=File.OpenRead(path)) using(var sha=SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(f)).Replace("-","");
    }
    internal static void Atomic(string path,byte[] data){
        Plain(path);
        string temp=path+"."+Guid.NewGuid().ToString("N");
        using(var f=new FileStream(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
            f.Write(data,0,data.Length); f.Flush(true);
        }
        if(File.Exists(path)) File.Replace(temp,path,null);
        else File.Move(temp,path);
    }
    static IEnumerable<string[]> Inventory(string name){
        using(var r=new StreamReader(Assembly.GetExecutingAssembly().GetManifestResourceStream(name))){
            string line;
            while((line=r.ReadLine())!=null) yield return line.Split(new[]{' '},3);
        }
    }
    internal static IEnumerable<string> Libraries(string steam){
        yield return steam;
        string file=Path.Combine(steam,@"steamapps\libraryfolders.vdf");
        if(File.Exists(file)){
            foreach(Match m in Regex.Matches(File.ReadAllText(file),@"""(?:path|\d+)""\s+""([A-Za-z]:\\[^""]+)""",RegexOptions.IgnoreCase))
                yield return m.Groups[1].Value.Replace(@"\\",@"\");
        }
    }
    internal static string Discover(){
        foreach(string root in new[]{
            Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam","SteamPath",null) as string,
            Registry.GetValue(@"HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\Valve\Steam","InstallPath",null) as string,
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),"Steam")}){
            if(String.IsNullOrWhiteSpace(root))continue;
            try {
                foreach(string lib in Libraries(root)){
                    string apps=Path.Combine(lib,"steamapps");
                    string acf=Path.Combine(apps,"appmanifest_286140.acf");
                    if(!File.Exists(acf))continue;
                    string data=File.ReadAllText(acf);
                    var dir=Regex.Match(data,@"""installdir""\s+""([^""\\/:]+)""",RegexOptions.IgnoreCase);
                    if(!dir.Success || !Regex.IsMatch(data,@"""buildid""\s+""489887""",RegexOptions.IgnoreCase))continue;
                    string candidate=Path.GetFullPath(Path.Combine(apps,"common",dir.Groups[1].Value));
                    if(File.Exists(Path.Combine(candidate,Exe)))return candidate;
                }
            } catch(IOException){} catch(UnauthorizedAccessException){}
        }
        return null;
    }
    internal void ValidateSource(string source){
        if(String.IsNullOrEmpty(source))throw new Problem("Check the installation","Select the Eidolon installation folder containing Binaries and UDKGame.");
        Plain(source);
        string s=Path.GetFullPath(source).TrimEnd('\\')+"\\";
        if(s.StartsWith(Root+"\\",Ignore)||(Root+"\\").StartsWith(s,Ignore))
            throw new Problem("Check the installation","Keep the launcher and Steam game in separate folders.");
        string exe=Path.Combine(s,Exe);
        Plain(exe);
        if(!File.Exists(exe)||Hash(exe)!=PayloadHash())
            throw new Problem("Unsupported Eidolon installation","Select the original Steam Eidolon folder. Only build 489887 is supported. Verify the game files in Steam if needed.");
        Registration(source);
    }
    // UE3 persists the giant render target at exit. Only reset the three VR
    // presentation keys, even if the preceding process exited abnormally.
    internal void RestoreWindow(){
        string path=Path.Combine(Game,"UDKGame/Config/UDKSystemSettings.ini");
        if(!File.Exists(path))return;
        Plain(path);
        string text=Latin.GetString(File.ReadAllBytes(path));
        var section=Regex.Match(text,@"(?ims)^\[SystemSettings\]\r?\n.*?(?=^\[|\z)");
        if(!section.Success)throw new Problem("Check the installation","Move the damaged UDKSystemSettings.ini out of Game\\UDKGame\\Config and retry.");
        string body=section.Value;
        foreach(string value in new[]{"ResX=1920","ResY=1080","Fullscreen=False"}){
            var key=new Regex(@"(?im)^"+value.Split('=')[0]+@"=[^\r\n]+");
            if(key.Matches(body).Count!=1)throw new Problem("Check the installation","Move UDKSystemSettings.ini out of Game\\UDKGame\\Config and retry.");
            body=key.Replace(body,value);
        }
        if(body!=section.Value)Atomic(path,Latin.GetBytes(text.Remove(section.Index,section.Length).Insert(section.Index,body)));
    }
    // UDK uses this Steam installation's GUID to look up its existing license
    // acceptance. Do not trigger the elevated UnSetup helper or edit the registry.
    static string Registration(string root){
        string path=Path.Combine(root,"Binaries","InstallInfo.xml");
        Plain(path);
        if(File.Exists(path)&&new FileInfo(path).Length<4096){
            var m=Regex.Match(File.ReadAllText(path),@"<InstallGuidString>([0-9A-Fa-f-]{36})</InstallGuidString>");
            Guid id;
            if(m.Success&&Guid.TryParseExact(m.Groups[1].Value,"D",out id)){
                var key=@"HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\UDK-"+id;
                if(Convert.ToString(Registry.GetValue(key,"EULAAccepted",null))=="1")return path;
            }
        }
        throw new Problem("Check the installation","Start Eidolon through Steam once, complete the standard UDK first-run prompts and exit. Then reopen EidolonVR.");
    }
    static string PayloadHash(){
        foreach(var row in Inventory("stock"))if(row[2]==Exe)return row[0];
        throw new InvalidDataException();
    }
    internal void VerifyMod(){
        foreach(var row in Inventory("mod")){
            string path=Path.Combine(Root,"Mod",row[1]);
            Plain(path);
            if(!File.Exists(path)||Hash(path)!=row[0])throw new Problem("Missing or damaged mod files","Extract the complete matching EidolonVR download again. Keep Game and Profile in place.");
        }
    }
    // Same-volume replacement. Never write through a destination link or overwrite a save.
    static void Copy(string src,string dst,string hash){
        Plain(src);Plain(dst);
        Directory.CreateDirectory(Path.GetDirectoryName(dst));
        string temp=Path.Combine(Path.GetDirectoryName(dst),Guid.NewGuid().ToString("N")+".part");
        File.Copy(src,temp,false);
        File.SetAttributes(temp,FileAttributes.Normal);
        if(Hash(temp)!=hash)throw new Problem("Check the installation","Unsupported game data. Verify Eidolon in Steam. File: "+Path.GetFileName(src));
        if(File.Exists(dst))File.Replace(temp,dst,null);
        else File.Move(temp,dst);
    }
    static void CheckTree(string dir){
        Plain(dir);
        foreach(string p in Directory.EnumerateFileSystemEntries(dir)){
            var attr=File.GetAttributes(p);
            if((attr&FileAttributes.ReparsePoint)!=0)throw new Problem("Check the installation","Move the linked file or folder out of Game before retrying.\n\n"+p);
            if((attr&FileAttributes.Directory)!=0)CheckTree(p);
        }
    }
    static void Edit(string root,string file,params string[] pairs){
        string path=Path.Combine(root,file);
        string old=Latin.GetString(File.ReadAllBytes(path)),text=old;
        for(int i=0;i<pairs.Length;i+=2){
            var rx=new Regex(pairs[i],RegexOptions.Multiline|RegexOptions.IgnoreCase);
            if(rx.Matches(text).Count!=1)throw new Problem("Check the installation","Unexpected game configuration in "+file);
            text=rx.Replace(text,pairs[i+1]);
        }
        if(text!=old)Atomic(path,Latin.GetBytes(text));
    }
    // Initialize from immutable defaults. Never import the player's generated flat INIs.
    static void Defaults(string dir){
        Edit(dir,"UDKGame/Config/DefaultSystemSettings.ini",@"^Fullscreen=True(?=\r?$)","Fullscreen=False");
        Edit(dir,"Engine/Config/BaseEngine.ini",@"^MaxSmoothedFrameRate=62(?=\r?$)","MaxSmoothedFrameRate=240",
            @"^StatsNotifyProvider_UDP=true(?=\r?$)","StatsNotifyProvider_UDP=false",
            @"^DoBeacon=True(?=\r?$)","DoBeacon=False",
            @"^SuppressRemoteControlAtStartup=False(?=\r?$)","SuppressRemoteControlAtStartup=True");
        Edit(dir,"Engine/Config/BaseSystemSettings.ini",@"^AllowPerFrameSleep=True(?=\r?$)","AllowPerFrameSleep=False");
        Edit(dir,"UDKGame/Config/DefaultEngineUDK.ini",@"^StereoEnable=false(?=\r?$)","StereoEnable=true",
             @"^DBAActive=true(?=\r?$)","DBAActive=false");
        Edit(dir,"UDKGame/Config/DefaultInput.ini",@"GBA_TurnLeft_Gamepad"",Command=""Axis aTurn Speed=1\.0",
             "GBA_TurnLeft_Gamepad\",Command=\"Axis aTurn Speed=0.457");
        string path=Path.Combine(dir,"UDKGame/Config/DefaultEngine.ini");
        File.AppendAllText(path,"\r\n[HardwareSurvey]\r\nLastSurveyVersion=10907\r\nLastSurveyDate=20991231\r\n",Latin);
    }
    // The stock title requests exclusive fullscreen when its options file is
    // absent, even with -WINDOWED. Write only first-run UE3 option tags.
    static void Tag(BinaryWriter w,string s){
        w.Write(s.Length+1);
        w.Write(Encoding.ASCII.GetBytes(s));
        w.Write((byte)0);
    }
    static void Option(BinaryWriter w,string name,object value){
        Tag(w,name);
        Tag(w,value is bool?"BoolProperty":value is float?"FloatProperty":"IntProperty");
        w.Write(value is bool?0:4);
        w.Write(0);
        if(value is bool)w.Write((bool)value);
        else if(value is float)w.Write((float)value);
        else w.Write((int)value);
    }
    static void FirstOptions(string dir){
        using(var w=new BinaryWriter(new FileStream(Path.Combine(dir,"Binaries/Win32/SettingsData.bin"),FileMode.CreateNew))){
            w.Write(1);w.Write(-1);
            Option(w,"masterVolume",100f);Option(w,"MusicVolume",100f);Option(w,"sfxVolume",100f);
            Option(w,"drawDist",75f);Option(w,"cloudDensity",75);Option(w,"faunaDensity",25);
            Option(w,"showHUDtips",true);Option(w,"realData",true);Option(w,"res",1);
            Tag(w,"None");
        }
    }
    const string Receipt=".eidolonvr-layout";
    const string Layout="489887 R2.2";
    // Expected private defaults, after applying the six accepted edits.
    static readonly Dictionary<string,string> DefaultsHashes=new Dictionary<string,string>{
        {"Engine/Config/BaseEngine.ini","38748E9F17CC89671D2D8FE41E28820CD7BCC77A4371CCBE02756A2E2CE55169"},
        {"Engine/Config/BaseSystemSettings.ini","A01758FBC1A0B9D619537BC0A81F6072FBBFE85FD53D409B79BE10EFF4067334"},
        {"UDKGame/Config/DefaultEngine.ini","F91283A5BDB6563BF768C4BF1E688CB71302E34909A9A72280D0E7B1CA66A69A"},
        {"UDKGame/Config/DefaultEngineUDK.ini","283081D793E3F475A1AF7C834DD92DC7BADF3910C3616F3382872B12D0B7FDA2"},
        {"UDKGame/Config/DefaultInput.ini","82D0A74743FC7DE95BBB217DD62357B1EB72FCB1A70DCFBF5E7BCCC8CF2987D5"},
        {"UDKGame/Config/DefaultSystemSettings.ini","65F835AB9E398ED68CE63AFFC175B2448496E1B7B0DAA1BC78DC9D4A4D88862B"}
    };
    static bool Deployed(string name){
        return name!="openxr_loader.dll";
    }
    internal string Prepare(string source,Action<string> status,bool full=false){
        VerifyMod();
        Plain(Game);
        bool fresh=!Directory.Exists(Game);
        if(File.Exists(Game))throw new Problem("Game folder unavailable","Move the file named Game aside or extract EidolonVR to a new writable folder.");
        if(!fresh)Owned();
        if(fresh||full||source!=null)ValidateSource(source);
        if(fresh&&new DriveInfo(Path.GetPathRoot(Root)).AvailableFreeSpace<1360000000L)throw Problem.Space();
        string dir=fresh?Path.Combine(Root,"Preparing-"+Guid.NewGuid().ToString("N").Substring(0,12)):Game;
        if(fresh){
            if(Directory.Exists(dir))throw new Problem("Check the installation","Preparation path is occupied.");
            Directory.CreateDirectory(dir);
        }
        string receipt=Path.Combine(dir,Receipt);
        string previous=File.Exists(receipt)&&new FileInfo(receipt).Length<65536?File.ReadAllText(receipt):"";
        var stamps=new HashSet<string>(previous.Split('\n'));
        bool upgrade=!previous.StartsWith(Layout+"\n",StringComparison.Ordinal);
        var next=new StringBuilder(Layout+"\n");
        var libraries=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        bool defaults=fresh;
        if(!fresh)foreach(var entry in DefaultsHashes){
            string dst=Path.Combine(dir,entry.Key);
            if(!File.Exists(dst)||Hash(dst)!=entry.Value){defaults=true;break;}
        }
        int n=0;
        foreach(var row in Inventory("stock")){
            string relative=row[2],dst=Path.Combine(dir,relative);
            bool binary=relative.StartsWith("Binaries/Win32/");
            if(binary)libraries.Add(Path.GetFileName(dst));
            bool custom=DefaultsHashes.ContainsKey(relative);
            bool critical=binary||relative.EndsWith("NomadHud.upk")||relative.Contains("/Config/");
            if(full){
                string original=Path.Combine(source,relative);
                Plain(original);
                if(!File.Exists(original)||Hash(original)!=row[0])
                    throw new Problem("Check your Steam copy","Verify Eidolon's files in Steam, then try Prepare or Repair VR again.");
            }
            if(relative==HudPackage.PathName){
                EnsureHud(dst,source,status);
                continue;
            }
            if(custom&&!defaults)continue;
            bool ok=false;
            if(!fresh&&!custom&&File.Exists(dst)&&new FileInfo(dst).Length==long.Parse(row[1])){
                // Timestamps only skip rehashing unchanged non-critical content.
                string stamp=relative+" "+File.GetLastWriteTimeUtc(dst).Ticks;
                ok=(!full&&!upgrade&&!critical&&stamps.Contains(stamp))||Hash(dst)==row[0];
            }
            if(!ok){
                if(source==null)throw new SourceRequired();
                if(++n%20==1)status("Preparing verified game files... "+n);
                Copy(Path.Combine(source,relative),dst,row[0]);
            }
            if(!critical)next.Append(relative).Append(' ').Append(File.GetLastWriteTimeUtc(dst).Ticks).Append('\n');
        }
        if(defaults){
            Defaults(dir);
            foreach(var entry in DefaultsHashes)if(Hash(Path.Combine(dir,entry.Key))!=entry.Value)
                throw new Problem("Repair could not finish","Verify Eidolon in Steam and extract a complete copy of EidolonVR before retrying.");
        }
        if(source!=null){
            string info=Registration(source),dest=Path.Combine(dir,"Binaries","InstallInfo.xml");
            if(!File.Exists(dest)||Hash(dest)!=Hash(info))Copy(info,dest,Hash(info));
        }
        try{Registration(dir);}catch(IOException){if(source==null)throw new SourceRequired();throw;}
        foreach(var row in Inventory("mod")){
            if(!Deployed(row[1]))continue;
            libraries.Add(row[1]);
            string dst=Path.Combine(dir,"Binaries/Win32",row[1]);
            if(!File.Exists(dst)||Hash(dst)!=row[0])Copy(Path.Combine(Root,"Mod",row[1]),dst,row[0]);
        }
        foreach(string dll in Directory.EnumerateFiles(Path.Combine(dir,"Binaries/Win32"),"*.dll"))
            if(!libraries.Contains(Path.GetFileName(dll)))
                throw new Problem("Unexpected file","Move this extra file out of the private game and try again.\n\n"+dll);
        Directory.CreateDirectory(Path.Combine(dir,"UDKGame/Logs"));
        SyncProfile(dir,true,false);
        string options=Path.Combine(dir,Settings);
        if(!File.Exists(options))FirstOptions(dir);
        else if(new FileInfo(options).Length==0)
            throw new Problem("Empty settings file","Move the empty SettingsData.bin out of Game\\Binaries\\Win32 to recreate windowed defaults.");
        if(previous!=next.ToString())Atomic(receipt,Encoding.UTF8.GetBytes(next.ToString()));
        if(fresh){
            File.WriteAllText(Path.Combine(dir,Marker),Owner);
            // A newly scanned DLL may briefly keep the stage open on Windows.
            for(int attempt=0;;attempt++){
                try{Directory.Move(dir,Game);break;}
                catch(IOException){if(attempt>=12 || Directory.Exists(Game))throw;}
                catch(UnauthorizedAccessException){if(attempt>=12)throw;}
                System.Threading.Thread.Sleep(250);
            }
        }
        RestoreWindow();
        Preserve(false);
        return fresh?"Prepared your private game.":"Ready";
    }
    internal sealed class SourceRequired : IOException {}
}
}


