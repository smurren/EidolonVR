using System;
using System.IO;
using System.Windows.Forms;

namespace EidolonVR {
internal sealed class Problem : IOException {
    internal readonly string Title;
    internal Problem(string title,string message,Exception cause=null):base(message,cause){Title=title;}
    internal static Problem Busy(){
        return new Problem("Installation in use","Close EidolonVR and its maintenance window, wait for the game to finish exiting, then try again.");
    }
    internal static Problem Space(){
        return new Problem("More disk space needed","Free space on the drive containing EidolonVR and try again. A new installation needs at least 1.36 GB plus space for progress and temporary files.");
    }
    internal static Problem Steam(){
        return new Problem("SteamVR is not ready","Please start SteamVR and make sure your headset is connected and ready. Then launch EidolonVR again.");
    }
    internal static Problem Runtime(){
        return new Problem("Check your VR runtime","Open SteamVR settings, choose OpenXR and make sure SteamVR is the current runtime. Then relaunch EidolonVR.");
    }
    internal static Problem VR(string detail){
        if(detail.StartsWith("capture reset:"))
            return new Problem("VR world capture unavailable","EidolonVR could not restore world capture after a graphics reset. Wait for Eidolon to close, then restart it. Keep the VR-Session logs if this recurs.");
        if(detail.StartsWith("image viewport"))return new Problem("VR viewport unavailable","Eidolon could not activate the requested stereo size. Try a different SteamVR rendering resolution and restart EidolonVR.");
        if(detail.StartsWith("panel extent limit"))return new Problem("Menu image unavailable","SteamVR must support a 2560 x 1440 menu image.");
        if(detail.StartsWith("eye extent limit") || detail.StartsWith("swapchain extent limit"))
            return new Problem("VR image limit too low","The recommended images exceed the graphics or packed stereo limits. Reduce SteamVR rendering resolution and restart EidolonVR.");
        if(detail.StartsWith("invalid stereo limits") || detail.StartsWith("two composition layers") || detail.StartsWith("stereo configuration"))
            return new Problem("Stereo display unavailable","EidolonVR needs two opaque stereo views, valid size and sample limits and two layers. Check your headset driver and SteamVR OpenXR selection.");
        if(detail.StartsWith("world capture") || detail.StartsWith("movie producer") || detail.StartsWith("swapchain") || detail.StartsWith("session/format") || detail.StartsWith("image") || detail.StartsWith("empty image"))
            return new Problem("VR images unavailable","SteamVR could not supply the requested single-sample BGRA stereo or menu images. Close other graphics applications, reduce SteamVR rendering resolution, restart EidolonVR and keep the VR-Session logs if this recurs.");
        if(detail.StartsWith("D3D12 ") || detail.StartsWith("binding queue"))
            return new Problem("VR graphics initialization failed","EidolonVR could not prepare the graphics device for VR. Wait for Eidolon to close, then reopen it. If this happens again, keep the VR-Session folder for support.");
        if(detail.Trim()=="system (-35)")return new Problem("Headset unavailable","Check the headset connection and wait until SteamVR shows the headset as ready. Then reopen EidolonVR.");
        if(detail.Contains("(-51)"))return Runtime();
        if(detail.StartsWith("SteamVR exited")||detail.StartsWith("READY timeout"))return Steam();
        return new Problem("VR could not continue","Check your headset and SteamVR, close any other VR games and try again. If this continues, use Prepare or Repair VR in EidolonVR-Manage.exe.");
    }
    internal static Problem Describe(Exception e,bool managing){
        if(e is Problem)return (Problem)e;
        int code=e.HResult&65535;
        if(code==112||code==39)return Space();
        if(code==32||code==33)return Busy();
        if(e is UnauthorizedAccessException||code==5)
            return new Problem("Folder access needed","Use a writable local folder outside Steam and Program Files. Close other programs using this folder and try again.");
        if(e is PathTooLongException)
            return new Problem("Folder path too long","Move the whole EidolonVR folder to a shorter writable local path and try again.");
        return new Problem(managing?"Maintenance could not finish":"EidolonVR could not start",
            "Close the game and check that the complete download is in a writable local folder. Verify Eidolon in Steam, then use Prepare or Repair VR in EidolonVR-Manage.exe. Keep Game and Profile safe.");
    }
    internal static void Show(IWin32Window owner,Exception error,bool managing){
        var issue=Describe(error,managing);
        MessageBox.Show(owner,issue.Message,issue.Title,MessageBoxButtons.OK,MessageBoxIcon.Warning);
    }
}
}
