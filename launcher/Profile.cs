using System;
using System.IO;
using System.Text;

namespace EidolonVR {
internal sealed partial class Install {
    internal const string Save="Binaries/Win32/SaveData.bin";
    internal const string Settings="Binaries/Win32/SettingsData.bin";
    internal const string Previous="PreviousSave.bin";
    static readonly string[] PlayerFiles={Save,Settings,Previous};
    internal string Profile {get{return Path.Combine(Root,"Profile");}}
    string EmptySlot {get{return Path.Combine(Profile,"EmptySlot");}}
    const string ProfileOwner="EidolonVR player data 1";

    static bool Present(string file){
        Plain(file);
        try{
            if((File.GetAttributes(file)&FileAttributes.Directory)!=0)
                throw new IOException("A directory occupies a file location.");
            return new FileInfo(file).Length>0;
        }catch(FileNotFoundException){return false;}
         catch(DirectoryNotFoundException){return false;}
    }
    void OpenProfile(){
        Plain(Profile);
        var marker=Path.Combine(Profile,".eidolonvr-profile");
        if(!Directory.Exists(Profile)){
            Directory.CreateDirectory(Profile);
            Atomic(marker,Encoding.ASCII.GetBytes(ProfileOwner));
        }
        Plain(marker);
        if(!File.Exists(marker)||File.ReadAllText(marker)!=ProfileOwner)
            throw new Problem("Check the Profile folder","EidolonVR cannot identify this Profile. Keep it safe and extract the mod to a separate folder.");
        Plain(EmptySlot);
        if(File.Exists(EmptySlot)&&File.ReadAllText(EmptySlot)!="Empty")
            throw new IOException("Invalid slot record.");
    }
    // A file is either absent, identical, or committed by same-directory
    // replacement. Keep its original time so an older copy cannot win a conflict.
    static void Transfer(string from,string to){
        string hash=Hash(from);
        if(Present(to)){
            if(Hash(to)==hash)return;
            if(File.GetLastWriteTimeUtc(to)>File.GetLastWriteTimeUtc(from))
                throw new Problem("Two different copies of your progress",
                    "Profile has a newer "+Path.GetFileName(to)+". Both copies have been kept. Back up Game and Profile and resolve the difference before trying again.");
        }
        Directory.CreateDirectory(Path.GetDirectoryName(to));
        Copy(from,to,hash);
        if(Hash(to)!=hash)throw new IOException("Player data verification failed.");
    }
    // The live game owns its files. Restore only absent or empty destinations.
    // An observed stock reset keeps the retained save available for recovery.
    void SyncProfile(string dir,bool restore,bool cleanExit){
        try{
            OpenProfile();
            foreach(var item in PlayerFiles){
                string live=Path.Combine(dir,item),kept=Path.Combine(Profile,Path.GetFileName(item));
                bool exists=Present(live),saved=Present(kept);
                if(restore){
                    if(!exists&&saved&&!(item==Save&&File.Exists(EmptySlot)))Transfer(kept,live);
                    continue;
                }
                if(exists){
                    Transfer(live,kept);
                    if(item==Save&&File.Exists(EmptySlot))File.Delete(EmptySlot);
                }else if(item==Save&&cleanExit&&saved&&!File.Exists(live)){
                    Atomic(EmptySlot,Encoding.ASCII.GetBytes("Empty"));
                }
            }
        }catch(Problem){throw;}
         catch(Exception e){
            throw new Problem("Could not protect your VR progress",
                "Keep both Game and Profile. Check available space and folder permissions, close any programs using your saves, then retry. No installation has been removed.",e);
        }
    }
    internal void Preserve(bool cleanExit){
        SyncProfile(Game,false,cleanExit);
    }
}
}
