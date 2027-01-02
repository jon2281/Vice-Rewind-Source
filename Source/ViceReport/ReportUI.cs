// Vice Mods support utility. Player-initiated only.
using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
[assembly: System.Reflection.AssemblyTitle("ViceReport")]
[assembly: System.Reflection.AssemblyDescription("Review and share a Vice mod report")]
[assembly: System.Reflection.AssemblyVersion("1.0.0.0")]
namespace ViceReports {
internal sealed class Window : Form {
    readonly Color ink=Color.FromArgb(237,243,253),dim=Color.FromArgb(189,202,224),baseColor=Color.FromArgb(16,23,39),
        box=Color.FromArgb(31,43,66),mint=Color.FromArgb(103,231,208),pink=Color.FromArgb(255,175,201);
    readonly Snapshot events;
    readonly Panel edit=new Panel(),review=new Panel();
    readonly TextBox title=new TextBox(),notes=new TextBox(),data=new TextBox();
    readonly CheckBox timeline=new CheckBox(),approve=new CheckBox(),archiveData=new CheckBox();
    readonly Button project;
    readonly ContextMenuStrip choices=new ContextMenuStrip();
    int selectedMod;
    readonly PictureBox thumbnail=new PictureBox(),reviewImage=new PictureBox();
    readonly Label alert=new Label(),destination=new Label(),explain=new Label(),sub=new Label(),imageInfo=new Label();
    Button remove,send,web,save,back,view,folder,copy;
    bool busy,submitted;
    internal Review current;
    string saved,issue;
    byte[] photo;
    readonly string storage;
    internal static bool Available{get{return File.Exists(Publish.Cli);}}
    public Window(Snapshot snap,string root){
        events=snap;storage=root;
        Text="Vice Mods  ·  Report an issue";
        Font=new Font("Segoe UI",10f); BackColor=baseColor;ForeColor=ink;
        AutoScaleMode=AutoScaleMode.Dpi; AutoScaleDimensions=new SizeF(96,96);
        ClientSize=new Size(744,656);MinimumSize=SizeFromClientSize(ClientSize);
        StartPosition=FormStartPosition.CenterScreen;FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=false;DoubleBuffered=true;ShowIcon=false;
        var heading=TextLabel(this,"Report an issue",28,16,500,41,22,true);
        TextLabel(this,"V I C E   /   S U P P O R T",506,28,208,23,9,true).ForeColor=mint;
        Place(this,sub,30,60,694,28);
        Place(this,edit,0,91,744,511); Place(this,review,0,91,744,511);
        Place(this,alert,30,609,686,43);alert.ForeColor=mint;
        TextLabel(edit,"Mod",30,0,232,26,10,true);
        project=Btn(edit,"",30,28,222,false,()=>choices.Show(project,new Point(0,project.Height)));
        project.AccessibleName="Choose mod";project.Height=32;
        for(int i=0;i<Review.Products.Length;i++){
            int choice=i;
            choices.Items.Add(Review.Products[i],null,(s,e)=>Choose(choice));
        }
        Choose(events.SuggestedProject);
        TextLabel(edit,"Issue title",270,0,450,26,10,true);
        Field(edit,title,270,28,444,31,100,false);
        TextLabel(edit,"What happened? Include your launcher and mod version.",30,72,684,26,10,true);
        Field(edit,notes,30,101,684,110,6000,true);
        notes.AcceptsReturn=true;
        TextLabel(edit,"What were you doing, what went wrong, and what did you expect?",30,215,686,28,9,false).ForeColor=dim;
        Place(edit,thumbnail,30,253,150,84);thumbnail.SizeMode=PictureBoxSizeMode.Zoom;thumbnail.BackColor=box;
        thumbnail.Click+=(s,e)=>Enlarge();
        Btn(edit,"Choose screenshot",196,254,172,false,Pick);
        remove=Btn(edit,"Remove",377,254,100,false,()=>SetImage(null));remove.Enabled=false;
        Place(edit,imageInfo,196,303,521,40);
        imageInfo.Text="Optional PNG or JPG. No automatic screen or video capture.";imageInfo.ForeColor=dim;
        Tick(edit,timeline,"Include the last 60 seconds of mod events",30,352,684,snap.Found!=0);
        timeline.Enabled=snap.Found!=0;
        Tick(edit,archiveData,"Add a ZIP copy of the timeline to the GitHub draft",30,384,684,false);
        archiveData.Enabled=timeline.Checked;
        timeline.CheckedChanged+=(s,e)=>{archiveData.Enabled=timeline.Checked;if(!timeline.Checked)archiveData.Checked=false;};
        Btn(edit,"Cancel",30,454,123,false,Close);
        view=Btn(edit,"Review report",514,454,200,true,Prepare);
        Place(review,destination,30,1,686,30);destination.Font=new Font(Font,FontStyle.Bold);destination.ForeColor=mint;
        Field(review,data,30,36,684,209,0,true);data.ReadOnly=true;data.BackColor=box;
        Place(review,reviewImage,30,257,144,81);reviewImage.SizeMode=PictureBoxSizeMode.Zoom;reviewImage.BackColor=box;
        reviewImage.Click+=(s,e)=>Enlarge();
        Place(review,explain,191,254,522,95);explain.ForeColor=dim;
        Tick(review,approve,"Show GitHub options  ·  submitted issues are public",30,355,684,false);
        approve.CheckedChanged+=(s,e)=>Buttons();
        back=Btn(review,"Edit",30,454,72,false,Write);
        save=Btn(review,"Save ZIP",110,454,102,false,()=>{SaveLocal();Reveal();});
        folder=Btn(review,"Folder",220,454,86,false,()=>Reveal());
        copy=Btn(review,"Copy ZIP",514,454,200,true,CopyReport);
        web=Btn(review,"GitHub draft",322,454,178,false,Browser);
        if(Available)send=Btn(review,"Post with GitHub CLI",508,394,206,false,Direct);
        TextLabel(review,"Copy ZIP, then paste into a chat that accepts files. You choose who receives it.",30,394,Available?462:684,54,9,false).ForeColor=dim;
        FormClosing+=(s,e)=>{if(busy)e.Cancel=true;};
        FormClosed+=(s,e)=>{if(thumbnail.Image!=null)thumbnail.Image.Dispose();choices.Dispose();};
        Write();
    }
    void Place(Control owner,Control c,int x,int y,int w,int h){
        c.Bounds=new Rectangle(x,y,w,h);c.ForeColor=ink;
        if(c is TextBox || c is ComboBox)c.BackColor=box;
        owner.Controls.Add(c);
    }
    Label TextLabel(Control parent,string text,int x,int y,int w,int h,float size,bool bold){
        var l=new Label{Text=text,Font=new Font("Segoe UI",size,bold?FontStyle.Bold:FontStyle.Regular),UseMnemonic=false};
        Place(parent,l,x,y,w,h);return l;
    }
    void Field(Control parent,TextBox b,int x,int y,int w,int h,int max,bool multi){
        b.Multiline=multi;b.BorderStyle=BorderStyle.FixedSingle;b.MaxLength=max;
        if(multi)b.ScrollBars=ScrollBars.Vertical;
        Place(parent,b,x,y,w,h);
    }
    void Tick(Control parent,CheckBox b,string text,int x,int y,int width,bool check){
        Place(parent,b,x,y,width,29);b.Text=text;b.Checked=check;b.UseVisualStyleBackColor=false;
    }
    Button Btn(Control owner,string text,int x,int y,int w,bool primary,Action action){
        var b=new Button{Text=text,FlatStyle=FlatStyle.Flat,Cursor=Cursors.Hand};
        Place(owner,b,x,y,w,42);b.FlatAppearance.BorderSize=0;b.BackColor=primary?mint:box;b.ForeColor=primary?baseColor:ink;
        b.Font=new Font("Segoe UI",10,FontStyle.Bold);
        b.Click+=(s,e)=>{try{action();}catch(Exception ex){Error(ex);}};return b;
    }
    void Notice(string text,bool warn=false){alert.ForeColor=warn?pink:mint;alert.Text=text;}
    void Error(Exception ex){
        Notice((ex is ArgumentException||ex is InvalidDataException||ex is InvalidOperationException||ex is IOException)?ex.Message:"Action failed. Check your selection or use Save ZIP.",true);
    }
    void Pick(){
        using(var picker=new OpenFileDialog{Filter="Screenshots|*.png;*.jpg;*.jpeg",CheckFileExists=true,Multiselect=false,RestoreDirectory=true,Title="Choose a screenshot to include"}){
            if(picker.ShowDialog(this)==DialogResult.OK)SetImage(ReportImage.ConvertFile(picker.FileName));
        }
    }
    internal void SetImage(byte[] bytes){
        Image im=null;
        if(bytes!=null)using(var stream=new MemoryStream(bytes))using(var temp=Image.FromStream(stream))im=new Bitmap(temp);
        Image old=thumbnail.Image;thumbnail.Image=reviewImage.Image=im;photo=bytes;if(old!=null)old.Dispose();
        imageInfo.Text=im==null?"Optional PNG or JPG. No automatic screen or video capture.":
            "Screenshot.png  ·  "+im.Width+" × "+im.Height+". Click the thumbnail to inspect it.";
        remove.Enabled=im!=null;
    }
    void Enlarge(){
        if(photo==null)return;
        using(var win=new Form{Text="Screenshot preview",BackColor=Color.Black,Size=new Size(1050,670),StartPosition=FormStartPosition.CenterParent}){
            var picture=new PictureBox{SizeMode=PictureBoxSizeMode.Zoom,Image=thumbnail.Image,Dock=DockStyle.Fill};
            win.Controls.Add(picture);win.ShowDialog(this);picture.Image=null;
        }
    }
    internal void Write(){
        review.Visible=false;edit.Visible=true;edit.BringToFront();approve.Checked=false;current=null;issue=null;saved=null;submitted=false;
        sub.Text="1 of 2    Write a report";sub.ForeColor=dim;
        Notice(events.Found==0?"No live mod timeline. You can still write a report.":"Local only. Check names and messages in your screenshot before sharing.");
        title.Select();
    }
    void Choose(int p){
        selectedMod=p;
        project.Text=Review.Products[p]+"    ▾";
        project.AccessibleDescription=Review.Products[p];
    }
    internal void Fill(int p,string name,string text){Choose(p);title.Text=name;notes.Text=text.Replace("\r\n","\n").Replace("\n","\r\n");}
    internal void Prepare(){
        var reviewItem=new Review(selectedMod,title.Text,notes.Text,timeline.Checked?events.Timeline():"",photo);
        current=reviewItem;issue=current.Issue(archiveData.Checked);
        edit.Visible=false;review.Visible=true;review.BringToFront();approve.Checked=false;
        sub.Text="2 of 2    Review before sharing";destination.Text="Local preview  ·  "+current.Project;
        data.Text=current.Title+"\r\n\r\n"+issue.Replace("\r","").Replace("\n","\r\n");data.SelectionStart=0;
        explain.Text=(photo!=null?"Screenshot.png included. Click to inspect it.":"No screenshot attached.")+
            "\r\nRemove names, passwords, private messages or spoilers. Text and pictures are not automatically redacted.";
        Notice("Nothing has been sent. Copy ZIP and Save ZIP both work offline.");Buttons();
    }
    void Buttons(){
        if(web==null)return;
        bool ok=Publish.Eligible(approve.Checked,current!=null,busy,submitted);
        approve.Enabled=!busy&&!submitted;
        back.Enabled=!busy;save.Enabled=!busy;folder.Enabled=!busy&&saved!=null;
        web.Visible=approve.Checked;web.Enabled=ok;
        if(send!=null){send.Enabled=ok;send.Visible=approve.Checked;}
        copy.Enabled=!busy&&current!=null;
        if(current!=null)destination.Text=approve.Checked?"Public option  ·  github.com/"+current.Repo:"Local preview  ·  "+current.Project;
    }
    internal string SaveLocal(){
        if(current==null)throw new InvalidOperationException("Review the report first.");
        if(saved==null||!File.Exists(saved))saved=current.Save(storage);
        else current.FileDrop(saved);
        Notice("Saved on this PC. You decide who gets the file.");Buttons();return saved;
    }
    void Reveal(){
        string selected=saved;
        if(selected!=null)Process.Start(new ProcessStartInfo(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),"explorer.exe"),"/select,\""+selected+"\""){UseShellExecute=false});
    }
    void CopyReport(){
        if(current==null||busy)return;
        string file=SaveLocal();
        try{
            Clipboard.SetFileDropList(current.FileDrop(file));
        }catch(System.Runtime.InteropServices.ExternalException){
            Notice("Clipboard busy. Use Folder and drag the ZIP into your message.");return;
        }
        Notice("ZIP copied. Paste with Ctrl+V or choose Folder to drag it. Nothing sent.");
    }
    void Browser(){
        if(!Publish.Eligible(approve.Checked,current!=null,busy,submitted))return;
        bool clipboard;string url=Publish.Draft(current,issue,out clipboard);
        var body=clipboard?"Copy the report to the clipboard and open the public GitHub draft? Paste with Ctrl+V.":"Open a prefilled public issue draft on GitHub? Your title and report will be sent to GitHub in the draft URL.";
        body+="\n\nYou choose when to submit. A local ZIP will be saved first."+(photo==null?"":" Drag Screenshot.png into the draft to include your picture.");
        if(MessageBox.Show(this,body,"Open GitHub draft",MessageBoxButtons.OKCancel,MessageBoxIcon.Information,MessageBoxDefaultButton.Button2)!=DialogResult.OK)return;
        SaveLocal();
        if(clipboard)Clipboard.SetText(issue);
        if(photo!=null)Reveal();
        Process.Start(new ProcessStartInfo(url){UseShellExecute=true});
        submitted=true;Buttons();
        Notice((clipboard?"Paste the report with Ctrl+V. ":"Check your draft. ")+(photo!=null?"Drag Screenshot.png into the draft. ":"")+"Submit on GitHub when ready.");
    }
    async void Direct(){
        if(!Publish.Eligible(approve.Checked,current!=null,busy,submitted))return;
        if(MessageBox.Show(this,"Post this public issue to "+current.Repo+" using your signed-in GitHub CLI?"+
            (photo!=null?"\nYour screenshot will also be uploaded.":"")+"\n\nAnyone can read your post.","Confirm public post",MessageBoxButtons.YesNo,MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
        try {
            string path=SaveLocal();busy=true;Buttons();Notice("Sending the approved report…");
            string url=await Task.Run(()=>Publish.Send(current,issue,path,true));submitted=true;Notice("Posted  ·  "+url);
        }catch(Exception ex){Error(ex);}
        finally{busy=false;Buttons();}
    }
}
static class Program {
    [STAThread] static void Main(string[] args){
        bool owned;
        using(var gate=new Mutex(true,@"Local\ViceModReport-Review-1",out owned)){
            if(!owned)return;
            try{
                Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new Window(Snapshot.Capture(args),Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Vice Mods","Reports")));
            }finally{gate.ReleaseMutex();}
        }
    }
}
}
