using System;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Diagnostics;
using System.Threading;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;

namespace EidolonVR {
internal sealed class Session {
    [DllImport("user32.dll")] static extern bool AllowSetForegroundWindow(int pid);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr handle,out uint pid);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w,IntPtr z,int x,int y,int width,int height,int flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder name,int max);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [StructLayout(LayoutKind.Sequential)] struct Rect {public int l,t,r,b;}
    readonly Install app;
    readonly Action<string> status;
    readonly string run;
    internal Session(Install app,Action<string> status){
        this.app=app; this.status=status;
        run=Path.Combine(app.Game,"VR-Session");
    }
    static void Fit(Process p){
        p.Refresh();
        IntPtr w=p.MainWindowHandle;
        var name=new StringBuilder(96);
        GetClassName(w,name,96);
        if(name.ToString()!="LaunchUnrealUWindowsClient")return;
        var old=SetThreadDpiAwarenessContext(new IntPtr(-4));
        try {
            Rect r,f;
            if(GetClientRect(w,out r)&&r.r>3000&&r.b>1400&&GetWindowRect(w,out f))
                SetWindowPos(w,IntPtr.Zero,0,0,1600+f.r-f.l-r.r,900+f.b-f.t-r.b,0x4016);
        } finally {SetThreadDpiAwarenessContext(old);}
    }
    internal static void Preflight(){
        RequireSteam(new ProcessStartInfo());
    }
    static void RequireSteam(ProcessStartInfo start){
        using(var machine=RegistryKey.OpenBaseKey(RegistryHive.LocalMachine,RegistryView.Registry32))
        using(var key=machine.OpenSubKey(@"SOFTWARE\Khronos\OpenXR\1")){
            string path=key==null?null:key.GetValue("ActiveRuntime") as string;
            if(!File.Exists(path)||!String.Equals(Path.GetFileName(path),"steamxr_win32.json",Install.Ignore))
                throw Problem.Runtime();
        }
        foreach(string name in new[]{"vrserver","vrcompositor","vrmonitor"}){
            int pid=0;
            foreach(var p in Process.GetProcessesByName(name))using(p){
                if(p.SessionId==Process.GetCurrentProcess().SessionId && !p.HasExited){
                    if(pid!=0)throw new Problem("EidolonVR could not continue","Multiple SteamVR processes. Restart SteamVR and retry.");
                    pid=p.Id;
                }
            }
            if(pid==0)throw Problem.Steam();
            start.EnvironmentVariables["EIDOLONVR_PID_"+name]=pid.ToString();
        }
    }
    // The accepted proxy publishes v4 with both hook installation results.
    internal static bool Arm(string path,out string stage){
        stage="control absent";
        if(!File.Exists(path))return false;
        using(var f=File.Open(path,FileMode.Open,FileAccess.ReadWrite,FileShare.ReadWrite)){
            stage="control bytes="+f.Length;
            if(f.Length!=4416)return false;
            using(var m=MemoryMappedFile.CreateFromFile(f,null,0,MemoryMappedFileAccess.ReadWrite,HandleInheritability.None,true))
            using(var v=m.CreateViewAccessor()){
                int version=v.ReadInt32(0),inner=v.ReadInt32(4),outer=v.ReadInt32(52);
                stage="control version="+version+" inner="+inner+" outer="+outer;
                if(version!=4||inner!=8||outer!=8)return false;
                if(v.ReadInt32(40)!=0||v.ReadInt32(44)!=0)throw new Problem("EidolonVR could not continue","VR could not start. Close other VR games and try again.");

                v.Write(40,1);
                return true;
            }
        }
    }
    internal static bool Ready(string path,long elapsed,long title,int settle,out string stage){
        stage="waiting for title";
        if(title<0 || elapsed-title<settle)return false;
        if(Arm(path,out stage))return true;
        if(elapsed-title>12000)
            throw new Problem("EidolonVR could not continue","The VR renderer did not attach. Keep Game and Profile in place. Please include the startup logs from Game\\VR-Session when reporting this problem.");
        return false;
    }
    static void Note(string path,long ms,string message){
        try{File.AppendAllText(path,ms+" ms "+message+Environment.NewLine);}
        catch(IOException){}catch(UnauthorizedAccessException){}
    }
    // The x64 supervisor needs the WOW64 module list for the x86 game.
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct Module {
        public uint size,id,process,globalCount,processCount;
        public IntPtr address;
        public uint bytes;
        public IntPtr handle;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=256)] public string name;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=260)] public string path;
    }
    [DllImport("kernel32.dll",SetLastError=true)] static extern IntPtr CreateToolhelp32Snapshot(uint flags,int process);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool Module32FirstW(IntPtr snapshot,ref Module module);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool Module32NextW(IntPtr snapshot,ref Module module);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr snapshot);
    static string Dispatch(int pid,string bin){
        const uint modules=8,modules32=16;
        IntPtr snapshot=CreateToolhelp32Snapshot(modules|modules32,pid);
        if(snapshot==new IntPtr(-1))return "snapshot error="+Marshal.GetLastWin32Error();
        try{
            var m=new Module{size=(uint)Marshal.SizeOf(typeof(Module))};
            if(!Module32FirstW(snapshot,ref m))return "enumeration error="+Marshal.GetLastWin32Error();
            do {
                if(String.Equals(m.name,"d3d9.dll",Install.Ignore))
                    return String.Equals(m.path,Path.Combine(bin,"d3d9.dll"),Install.Ignore)?"private d3d9":"other d3d9";
            }while(Module32NextW(snapshot,ref m));
            return Marshal.GetLastWin32Error()==18?"d3d9 absent":"module list incomplete";
        }finally{CloseHandle(snapshot);}
    }
    static string Tail(string path,ref long offset){
        if(!File.Exists(path))return "";
        using(var f=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
            if(f.Length<=offset)return "";
            f.Position=offset;
            byte[] buf=new byte[Math.Min(65536,f.Length-offset)];
            int n=f.Read(buf,0,buf.Length);
            offset=f.Position;
            return Encoding.ASCII.GetString(buf,0,n).Replace("\0","");
        }
    }
    internal static void PreserveStartup(string run){
        var summary=new StringBuilder();
        foreach(string name in new[]{"startup.log","dispatch.log","factory.log","runtime.log","Error.txt","handoff.log","title-input.log"}){
            string path=Path.Combine(run,name);
            Install.Plain(path);
            if(!File.Exists(path))continue;
            using(var reader=File.OpenText(path)){
                var buffer=new char[8192];
                summary.AppendLine(name).Append(buffer,0,reader.ReadBlock(buffer,0,buffer.Length)).AppendLine();
            }
        }
        if(summary.Length>0)Install.Atomic(Path.Combine(run,"previous.log"),Encoding.UTF8.GetBytes(summary.ToString()));
        File.Delete(Path.Combine(run,"runtime.log"));
    }
    internal void Play(){
        var start=new ProcessStartInfo(Path.Combine(app.Bin,"UDK.exe"));
        start.UseShellExecute=false;
        start.WorkingDirectory=app.Bin;
        var env=start.EnvironmentVariables;
        var keys=new string[env.Count];env.Keys.CopyTo(keys,0);
        foreach(string k in keys)if(k.StartsWith("EIDOLONVR_",Install.Ignore))env.Remove(k);
        string id=Guid.NewGuid().ToString("N");
        string prefix=@"Local\EidolonVR-"+id;
        string record=Path.Combine(run,"control.log"),log=Path.Combine(run,"Game.log"),error=Path.Combine(run,"Error.txt");
        // Stock UDK's propagation listener (UDP 9989) honors MULTIHOME.
        // The separate mobile tilt listener binds independently of this option.
        start.Arguments="-NOHOMEDIR -NOSTEAM -NOREMOTECONTROL -MULTIHOME=127.0.0.1 -WINDOWED ResX=1920 ResY=1080 -ForceRes -FORCELOGFLUSH ABSLOG=\""+log+"\"";
        foreach(string flag in new[]{"ROOM","RAIN","RAIN_FIX","SPLIT_FENCE","CONSTANTS","STEREO_BOUNDARY",
              "PRESENT_IMMEDIATE","HEADSET_YAW","WORLD","GAMEPLAY"})env["EIDOLONVR_"+flag]="1";
        // Keep UE3's slot zero and original keyboard artwork. The native
        // adapter admits activity from validated HID and XR sources.
        env["EIDOLONVR_MOTION_TRIAL"]=env["EIDOLONVR_SENSE_OPTIONS"]="1";
        env["EIDOLONVR_GETTER_DIAGNOSTIC"]=record;
        env["EIDOLONVR_D3D9_DIAGNOSTICS"]=Path.Combine(run,"dispatch.log");
        env["EIDOLONVR_FACTORY_LOG"]=Path.Combine(run,"factory.log");
        string startup=Path.Combine(run,"startup.log");
        env["EIDOLONVR_TITLE"]=prefix+"-hud";
        env["EIDOLONVR_VR_EVENTS"]=prefix;
        env["EIDOLONVR_VR_LOG"]=Path.Combine(run,"Worker.log");
        env["EIDOLONVR_SESSION"]=run;
        env["EIDOLONVR_ERROR"]=error;
        string mod=Path.Combine(app.Root,"Mod");
        // The loader must use the same registered runtime checked below.
        if(!String.IsNullOrEmpty(env["XR_RUNTIME_JSON"]))
            throw new Problem("EidolonVR could not continue","A custom VR runtime is set. Try opening EidolonVR.exe directly from File Explorer with SteamVR selected as the current OpenXR runtime.");
        RequireSteam(start);
        env["EIDOLONVR_XR_MANUAL"]="1";
        env["EIDOLONVR_XR_CLIENT"]=Path.Combine(mod,"openxr_loader.dll");
        Directory.CreateDirectory(run);
        PreserveStartup(run);
        // Reserved transient files in the owned installation only. UDK archives
        // an existing ABSLOG automatically, so start with an empty log slot.
        foreach(string name in new[]{"Game.log","control.log","Error.txt","Worker.log","launch-grant.txt","print.txt","xr-frames.csv","startup.log","dispatch.log","factory.log","handoff.log","title-input.log"}){
            string path=Path.Combine(run,name);
            Install.Plain(path);
            File.Delete(path);
        }
        string save=Path.Combine(app.Bin,"SaveData.bin");
        if(File.Exists(save)&&new FileInfo(save).Length>0)
            Install.Atomic(Path.Combine(app.Game,"PreviousSave.bin"),File.ReadAllBytes(save));
        env["TMP"]=env["TEMP"]=run;
        using(var stop=new EventWaitHandle(false,EventResetMode.ManualReset,prefix+"-stop"))
        using(var done=new EventWaitHandle(false,EventResetMode.ManualReset,prefix+"-done"))
        using(var hud=new EventWaitHandle(false,EventResetMode.ManualReset,prefix+"-hud"))
        using(var recenter=new EventWaitHandle(false,EventResetMode.AutoReset,prefix+"-recenter"))
        using(var hold=File.OpenRead(start.FileName)){
            status("Starting Eidolon...");
            using(var p=Process.Start(start)){
                bool armed=false,closing=false,playing=false;
                var clock=Stopwatch.StartNew();
                string stage="waiting for title";
                try {
                    // Delegate only to this child. Windows decides whether the
                    // child may activate its own viewport at title readiness.
                    bool granted=AllowSetForegroundWindow(p.Id);
                    Note(startup,clock.ElapsedMilliseconds,"process started pid="+p.Id+" granted="+granted);
                    bool observed=false;
                    IntPtr previous=IntPtr.Zero;
                    int changes=0;
                    string text="";long pos=0, titleAt=-1;
                    while(!p.WaitForExit(100)){
                        text+=Tail(log,ref pos);
                        if(File.Exists(error) && new FileInfo(error).Length>0)throw Problem.VR(File.ReadAllText(error));
                        if(text.Contains("Log: Closing by request") || text.Contains("Log: All Windows Closed")){
                            closing=true;
                            stop.Set();
                            break;
                        }
                        if(done.WaitOne(0))break;
                        if(!armed){
                            IntPtr current=GetForegroundWindow();
                            if(current!=previous && changes<12){
                                previous=current;
                                changes++;
                                uint pid;
                                GetWindowThreadProcessId(current,out pid);
                                var name=new StringBuilder(80);
                                if(pid==p.Id)GetClassName(current,name,80);
                                Note(startup,clock.ElapsedMilliseconds,"foreground pid="+pid+" hwnd="+current+" "+name);
                            }
                            Fit(p);
                            if(text.IndexOf("console: setres 1920x1080f",Install.Ignore)>=0)
                                throw new Problem("EidolonVR could not continue","Eidolon requested exclusive fullscreen. Check the VR window settings.");
                            if(titleAt<0 && text.Contains("Steam Client API Disabled!") && text.Contains("Bringing World nmdworld.TheWorld up for play")
                                && text.IndexOf("console: setres 1920x1080w",Install.Ignore)>=0){
                                titleAt=clock.ElapsedMilliseconds;
                                Note(startup,titleAt,"title ready, "+Dispatch(p.Id,app.Bin));
                            }
                            const int settle=350;
                            if(Ready(record,clock.ElapsedMilliseconds,titleAt,settle,out stage)){
                                armed=true;
                                Note(startup,clock.ElapsedMilliseconds,stage+" armed");
                                status("Starting VR. Choose Play when the title appears in the headset.");
                            }
                            if(clock.Elapsed.TotalSeconds>90)throw new Problem("EidolonVR could not continue","Eidolon did not reach the stereo title. Check that the game works through Steam, then use Prepare or Repair VR in EidolonVR-Manage.exe.");
                        }
                        else if(!observed){
                            IntPtr actual=GetForegroundWindow();
                            uint owner;
                            GetWindowThreadProcessId(actual,out owner);
                            Note(startup,clock.ElapsedMilliseconds,"after arm pid="+owner+" hwnd="+actual);
                            observed=true;
                        }
                        if(!playing && text.Contains("ScriptLog: just after hud started")){
                            hud.Set();playing=true;status("Playing in VR. Use the game menu to exit.");
                        }
                        if(armed && text.Length>512)text=text.Substring(text.Length-512);
                    }
                    closing|=Tail(log,ref pos).Contains("Log: Closing by request");
                    if(!closing && (File.Exists(error) || (!p.HasExited && done.WaitOne(0)))){
                        if(File.Exists(error)){
                            string why=File.ReadAllText(error);
                            Note(startup,clock.ElapsedMilliseconds,"renderer error "+why.Trim());
                            throw Problem.VR(why);
                        }
                        throw Problem.VR("");
                    }
                    if(!armed)throw new Problem("EidolonVR could not continue","Eidolon exited before stereo activation. Check that the game works through Steam, then use Prepare or Repair VR in EidolonVR-Manage.exe.");
                } finally {
                    Note(startup,clock.ElapsedMilliseconds,"stop requested "+stage+" exited="+p.HasExited);
                    stop.Set();
                    if(!p.HasExited && !p.WaitForExit(5000)){
                        if(!closing)Note(startup,clock.ElapsedMilliseconds,"window close requested="+p.CloseMainWindow());
                        status("Waiting for Eidolon to exit. If necessary, close its window.");
                        p.WaitForExit();
                    }
                    Note(startup,clock.ElapsedMilliseconds,"exit="+p.ExitCode);
                    app.RestoreWindow();
                }
                if(p.ExitCode!=0)throw new Problem("EidolonVR could not continue","Eidolon exited unexpectedly. Check that the game works through Steam, then use Prepare or Repair VR in EidolonVR-Manage.exe.");
            }
        }
    }
}
}
