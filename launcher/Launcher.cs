using System;
using System.IO;
using System.Windows.Forms;

namespace EidolonVR {
internal static class Launcher {
    [STAThread] static void Main(string[] args){
        try{
            var app=new Install(AppDomain.CurrentDomain.BaseDirectory);
            if(Management(args)){
                Application.EnableVisualStyles();
                Exclusive(app,delegate{using(var form=new Maintenance(app))Application.Run(form);});
            }else{
                var session=new Session(app,Quiet);
                Exclusive(app,delegate{
                    Session.Preflight();
                    Start(app,PickGame,session.Play);
                });
            }
        }catch(Exception e){Problem.Show(null,e,false);}
    }
    internal static bool Management(string[] args){
        if(args.Length==0)return false;
        if(args.Length==1&&args[0]=="--manage")return true;
        throw new Problem("Unknown option","Double-click EidolonVR.exe to play or EidolonVR-Manage.exe for installation options.");
    }
    static void Quiet(string message){}
    internal static string PickGame(){
        using(var picker=new FolderBrowserDialog{Description="Eidolon was not found. In Steam, choose Manage > Browse local files. Select the Eidolon folder containing Binaries and UDKGame.",ShowNewFolderButton=false})
            return picker.ShowDialog()==DialogResult.OK?picker.SelectedPath:null;
    }
    internal static void RejectRunningGame(Install app){
        foreach(var p in System.Diagnostics.Process.GetProcessesByName("UDK"))using(p){
            if(!p.HasExited&&String.Equals(p.MainModule.FileName,Path.Combine(app.Bin,"UDK.exe"),Install.Ignore))
                throw Problem.Busy();
        }
    }
    internal static void Exclusive(Install app,Action body){
        using(var mutex=new System.Threading.Mutex(false,@"Local\EidolonVR-Player")){
            bool acquired;
            try { acquired=mutex.WaitOne(0); } catch(System.Threading.AbandonedMutexException){acquired=true;}
            if(!acquired)throw Problem.Busy();
            try{
                string lease=Path.Combine(app.Root,"EidolonVR.lock");
                Install.Plain(lease);
                using(var held=File.Open(lease,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None)){
                    RejectRunningGame(app);
                    body();
                }
            }finally{mutex.ReleaseMutex();}
        }
    }
    internal static void Start(Install app,Func<string> pick,Action play){
        string source=null;
        if(!Directory.Exists(app.Game)){
            source=Install.Discover()??pick();
            if(source==null)return;
        }
        try{app.Prepare(source,Quiet);}
        catch(Install.SourceRequired){
            source=Install.Discover()??pick();
            if(source==null)return;
            app.Prepare(source,Quiet);
        }
        play();
        app.Preserve(true);
    }
}
}
