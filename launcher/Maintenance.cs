using System;
using System.Drawing;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace EidolonVR {
internal sealed class Maintenance : Form {
    readonly Button repair=new Button(),remove=new Button(),close=new Button();
    readonly Label status=new Label();
    readonly Install app;
    bool busy;

    internal Maintenance(Install install){
        app=install;
        Text="EidolonVR  |  Installation";
        Font=new Font("Segoe UI",10);
        AutoScaleMode=AutoScaleMode.Dpi;
        FormBorderStyle=FormBorderStyle.FixedDialog;
        MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
        ClientSize=new Size(518,294);
        BackColor=Color.FromArgb(23,46,47);ForeColor=Color.WhiteSmoke;
        var title=new Label{Text="EidolonVR",AutoSize=true,Font=new Font("Georgia",23),Location=new Point(22,17)};
        var info=new Label{Text="Manage the private game copy. Your Steam installation stays unchanged. Save backups and settings stay in Profile."};
        info.SetBounds(26,70,468,58);
        ButtonStyle(repair,"Prepare or Repair VR",26,137,224);
        ButtonStyle(remove,"Remove VR Installation",262,137,230);
        ButtonStyle(close,"Close",388,232,104);
        repair.BackColor=Color.FromArgb(197,224,192);repair.ForeColor=BackColor;
        status.SetBounds(26,197,354,82);
        status.Text="SteamVR is not needed for maintenance.";
        Controls.AddRange(new Control[]{title,info,repair,remove,status,close});
        CancelButton=close;
        close.Click+=(s,e)=>Close();
        repair.Click+=(s,e)=>Run(false);
        remove.Click+=(s,e)=>Run(true);
        FormClosing+=(s,e)=>{if(busy&&e.CloseReason==CloseReason.UserClosing)e.Cancel=true;};
    }
    static void ButtonStyle(Button b,string text,int x,int y,int width){
        b.SetBounds(x,y,width,42);b.Text=text;b.FlatStyle=FlatStyle.Flat;
    }
    async void Run(bool uninstall){
        if(busy)return;
        if(uninstall&&MessageBox.Show(this,
            "Remove the private Game folder? Your VR progress, settings and backup will stay in Profile. The mod and your Steam game will stay installed.",
            "Remove VR Installation",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
        bool finished=false;
        try{
            busy=true;repair.Enabled=remove.Enabled=close.Enabled=false;
            string source=null;
            if(!uninstall){
                source=Install.Discover()??Launcher.PickGame();
                if(source==null)return;
            }
            status.Text=uninstall?"Protecting progress and removing the VR copy...":"Checking the Steam and VR copies...";
            await Task.Run(()=>Apply(app,uninstall,source));
            finished=true;
            status.Text=Complete;
        }catch(Exception e){
            status.Text="No further changes will be made.";
            Problem.Show(this,e,true);
        }finally{
            busy=false;repair.Enabled=remove.Enabled=close.Enabled=true;
        }
        if(CloseWhenDone(uninstall,finished))Close();
    }
    internal const string Complete="Ready to play. Close this window and open EidolonVR.exe.";
    internal static bool CloseWhenDone(bool removing,bool completed){return removing&&completed;}
    internal static void Apply(Install app,bool removing,string source){
        Launcher.RejectRunningGame(app);
        if(removing)app.Remove();
        else app.Prepare(source,delegate{},true);
    }
}
}
