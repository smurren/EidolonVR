using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

internal static class ManageEntry {
    [STAThread] static void Main(){
        try{
            string root=AppDomain.CurrentDomain.BaseDirectory;
            using(Process.Start(new ProcessStartInfo(Path.Combine(root,"EidolonVR.exe"),"--manage"){
                WorkingDirectory=root,UseShellExecute=false,CreateNoWindow=true
            })){}
        }catch(Exception){
            MessageBox.Show("Keep both executables together. Re-extract the complete EidolonVR download and try again.",
                "Could not open EidolonVR",MessageBoxButtons.OK,MessageBoxIcon.Warning);
        }
    }
}
