using System;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Linq;
using System.Collections.Generic;
using System.IO.MemoryMappedFiles;
using System.Windows.Forms;
namespace ViceReports {
static class Tests {
    static int checks;
    static void Check(bool pass,string why="check"){checks++;if(!pass)throw new InvalidOperationException(why+" #"+checks);}
    static void Invalid(Action op){try{op();}catch(ArgumentException){checks++;return;}throw new Exception("Accepted invalid data");}
    static void U(byte[] b,int where,uint v){BitConverter.GetBytes(v).CopyTo(b,where);}
    static void T(byte[] b,int where,ulong v){BitConverter.GetBytes(v).CopyTo(b,where);}
    static byte[] Sample(uint kind){
        var b=new byte[Snapshot.Region];U(b,0,0x31525656);U(b,4,1);U(b,8,109);U(b,12,kind);U(b,16,8);U(b,20,6);T(b,24,1);
        for(int i=0;i<6;i++){int n=32+16*i;T(b,n,new ulong[]{39999,40000,99999,100001,59000,91000}[i]);U(b,n+8,(kind==1?new uint[]{10,4,6,10,999,34}:new uint[]{20,22,25,20,999,31})[i]);U(b,n+12,i==5?(kind==1?3U:4U):0U);}
        return b;
    }
    static string Entry(ZipArchive z,string name){using(var r=new StreamReader(z.GetEntry(name).Open()))return r.ReadToEnd();}
    static void EnsureTree(Control parent){
        var handle=parent.Handle;
        foreach(Control child in parent.Controls)EnsureTree(child);
        parent.PerformLayout();
    }
    static void Draw(Window w,string path){
        EnsureTree(w);
        w.CreateControl();
        using(var bitmap=new Bitmap(w.ClientSize.Width,w.ClientSize.Height)){
            using(var g=Graphics.FromImage(bitmap)){g.Clear(w.BackColor);}
            // Render the test window off screen. No screen capture, UI input or network calls.
            using(var full=new Bitmap(w.Width,w.Height)){
                w.DrawToBitmap(full,new Rectangle(Point.Empty,full.Size));
                full.Save(path,System.Drawing.Imaging.ImageFormat.Png);
            }
        }
    }
    [STAThread]static int Main(string[] args){
        try{
            Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
            string temp=Path.Combine(args[0],"mock-"+Guid.NewGuid().ToString("N").Substring(0,7));
            Directory.CreateDirectory(temp);
            var s=new Snapshot{End=100000};
            var a=Sample(1);var b=Sample(2);
            Check(!s.Consume(null,109,1));Check(!s.Consume(new byte[10],109,1));
            foreach(int field in new[]{0,4,8,12,16,24}){var bad=(byte[])a.Clone();U(bad,field,100001);Check(!s.Consume(bad,109,1));}
            Check(s.Consume(a,109,1));Check(s.SuggestedProject==1);
            Check(s.Consume(b,109,2));Check(s.SuggestedProject==0);
            var alone=new Snapshot{End=100000};
            Check(alone.Consume(b,109,2) && alone.SuggestedProject==0);
            foreach(var name in new[]{"tequila","tequila-native","vodka-continued","vodka-native","vodka","victory","hustler"})
                Check(Snapshot.Runners.Contains(name));
            foreach(var name in new[]{"tequila-launcher","vodka-continued-launcher","shadermaker","packtool"})
                Check(!Snapshot.Runners.Contains(name));
            foreach(uint code in new uint[]{24,29,30})
                Check(Snapshot.Label(1,code,1)==null && Snapshot.Label(2,code,1)==null);
            string text=s.Timeline();
            Check(s.Rows.Count==6);Check(text.Contains("60.0s"));Check(text.Contains("helicopter"));
            Check(!text.Contains("Host clip"));Check(!text.Contains("keyboard"));Check(!text.Contains("999"));Check(!text.Contains("109"));
            Check(Snapshot.Label(1,36,1)==null && Snapshot.Label(2,36,1)=="Car trail requested");
            Check(Snapshot.Label(2,36,2)=="Bike trail requested" && Snapshot.Label(2,36,3)==null);
            Check(Snapshot.Label(1,29,4)==null&&Snapshot.Label(2,31,100)==null&&Snapshot.Label(2,25,uint.MaxValue)==null);
            var full=new Snapshot{End=100000};var many=new byte[Snapshot.Region];Array.Copy(a,many,32);U(many,20,1003);
            for(int i=0;i<512;++i){int offset=32+16*i;T(many,offset,50000UL+(ulong)i);U(many,offset+8,6);}
            Check(full.Consume(many,109,1)&&full.Rows.Count==512&&full.Timeline().Contains("buffer full"));
            foreach(uint mod in new uint[]{1,2}){
                uint id=(uint)System.Diagnostics.Process.GetCurrentProcess().Id;
                using(var m=MemoryMappedFile.CreateNew(@"Local\ViceReport1-"+id+"-"+mod,Snapshot.Region))
                using(var v=m.CreateViewAccessor()){
                    var raw=Sample(mod);U(raw,8,id);ulong now=Snapshot.GetTickCount64();
                    T(raw,32+16*5,now);v.WriteArray<byte>(0,raw,0,raw.Length);
                    var snap=Snapshot.Capture(new[]{"--review",id.ToString(),now.ToString()});
                    Check(snap.Found==1&&snap.Rows.Count>=1);
                }
            }
            for(int i=0;i<16;i++)Check(Publish.Eligible((i&1)>0,(i&2)>0,(i&4)>0,(i&8)>0)==(i==3));
            Invalid(()=>new Review(3,"Crash","yes","",null));
            Invalid(()=>new Review(0," ","note","",null));Invalid(()=>new Review(1,"Title"," ","",null));
            Invalid(()=>new Review(1,"Title",new string('c',6001),"",null));
            const string title="Plane duplicates after boarding";
            const string notes="After boarding, a second plane appeared.\nI expected only one.";
            string png=Path.Combine(temp,"private-location-ID.png");
            using(var shot=new Bitmap(2400,1600)){
                using(var g=Graphics.FromImage(shot)){g.Clear(Color.DarkSlateBlue);g.FillEllipse(Brushes.Salmon,720,320,960,960);}
                shot.Save(png,System.Drawing.Imaging.ImageFormat.Png);
            }
            File.AppendAllText(png,"NEVER_INCLUDE_PERSONAL_IMAGE_METADATA");
            var picture=ReportImage.ConvertFile(png);
            Check(!Encoding.ASCII.GetString(picture).Contains("NEVER_INCLUDE_PERSONAL"));
            using(var m=new MemoryStream(picture))using(var decoded=Image.FromStream(m))Check(decoded.Width==1620&&decoded.Height==1080);
            string broken=Path.Combine(temp,"broken.png");File.WriteAllText(broken,"this is not a valid png or JPEG");
            try{ReportImage.ConvertFile(broken);return 2;}catch(ArgumentException){checks++;}
            for(int proj=0;proj<3;++proj)for(int mask=0;mask<4;mask++){
                var model=new Review(proj,title,notes,(mask&1)>0?text:"",(mask&2)>0?picture:null);
                var path=model.Save(temp);
                Check(File.ReadAllBytes(path).SequenceEqual(model.Zip(false)));
                using(var z=ZipFile.OpenRead(path)){
                    Check(Entry(z,"Report.txt").Contains(notes));
                    Check((z.GetEntry("Timeline.txt")!=null)==((mask&1)!=0));
                    Check((z.GetEntry("Screenshot.png")!=null)==((mask&2)!=0));
                    Check(z.Entries.All(e=>!e.FullName.Contains("private")&&e.Name==e.FullName));
                }
                Check(!model.Issue(false).Contains("<details>"));
                if((mask&1)>0){
                    string section=model.Issue(true).Split(new[]{"</summary>"},StringSplitOptions.None)[1].Split('<')[0];
                    using(var stream=new MemoryStream(Convert.FromBase64String(section)))
                    using(var z=new ZipArchive(stream,ZipArchiveMode.Read)){
                        Check(z.Entries.Count==1&&Entry(z,"Timeline.txt")==text);
                    }
                }
                bool clip;
                var url=Publish.Draft(model,model.Issue(true),out clip);
                Check(url.StartsWith("https://github.com/"+Review.Repos[proj]+"/issues/new?title=")&&url.Length<=1800);
                Check(!url.Contains("private-location")&&!model.Issue(true).Contains("private-location"));
                Check(Publish.ExpectedUrl("https://github.com/"+model.Repo+"/issues/1",model));
                Check(!Publish.ExpectedUrl("https://github.com/"+model.Repo+"/issues/1?x",model));
                Check(Publish.Arguments(model).Contains("--attach")==((mask&2)>0));
                Check(!Publish.Arguments(model).Contains(notes));
                try{Publish.Send(model,"",path,false);return 3;}catch(InvalidOperationException){checks++;}
                bool needPaste;
                Publish.Draft(model,new string('x',2000),out needPaste);Check(needPaste);
            }
            var longForm=new Review(2,"Backslash \" --repo=x/other",new string('é',6000),full.Timeline(),null);
            Check(longForm.Issue(true).Length<63500&&Publish.Arguments(longForm).Contains("\\\""));
            using(var w=new Window(s,temp)){
                w.Fill(0,title,notes);w.SetImage(picture);Draw(w,Path.Combine(args[0],"Write.png"));
                w.Prepare();Check(w.current.Picture!=null);Draw(w,Path.Combine(args[0],"Review.png"));
                var first=w.SaveLocal();Check(w.SaveLocal()==first);
                var files=w.current.FileDrop(first);
                Check(files.Count==1 && files[0]==first && files[0].EndsWith(".zip"));
                Check(!files.Contains(png));
                try{w.current.FileDrop(png);return 10;}catch(IOException){checks++;}
                var forged=Path.Combine(temp,"changed.zip");
                File.WriteAllBytes(forged,new byte[]{65,66,67});
                try{w.current.FileDrop(forged);return 11;}catch(IOException){checks++;}
                var damaged=File.ReadAllBytes(first);damaged[0]^=1;
                File.WriteAllBytes(forged,damaged);
                try{w.current.FileDrop(forged);return 12;}catch(IOException){checks++;}
                w.Write();w.SetImage(null);w.Fill(2,"Testing the profile","Text only");w.Prepare();Check(w.current.Picture==null);
                var second=w.SaveLocal();Check(second!=first);
                Check(w.current.FileDrop(second).Count==1);
                Check(Path.GetFileName(second)=="Vodka-Presence.zip");
                Check(w.current.FileDrop(second)[0]==second);
                try{w.current.FileDrop(first);return 13;}catch(IOException){checks++;}
                Console.WriteLine("Verified ZIP clipboard file lists without accessing the system clipboard.");
            }
            Console.WriteLine("{0} reporter checks passed. No live post or browser launched.",checks);return 0;
        }catch(Exception ex){Console.Error.WriteLine(ex);return 1;}
    }
}
}
