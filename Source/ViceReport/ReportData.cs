// Vice Mods support utility. GPL-3.0, offline until the player chooses to share.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.IO.MemoryMappedFiles;
using System.Linq;
using System.Text;
using System.Threading;
using System.Runtime.InteropServices;
using System.Drawing;
using System.Drawing.Imaging;
using System.Drawing.Drawing2D;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
namespace ViceReports {
internal sealed class Snapshot {
    internal const int Capacity=512, Region=32+Capacity*16;
    [DllImport("kernel32.dll")] internal static extern ulong GetTickCount64();
    internal readonly List<Tuple<ulong,string>> Rows=new List<Tuple<ulong,string>>();
    internal string Info="";
    internal ulong End;
    internal int Found;
    bool radioSeen,rewindSeen;
    internal int SuggestedProject { get { return radioSeen && !rewindSeen ? 1 : 0; } }
    // Exact executable stems only. Read our own session buffers, never window text or process arguments.
    internal static readonly string[] Runners={"tequila","tequila-native","vodka-continued","vodka","vodka-native","victory","gta6","larp","hustler"};
    internal static string Label(uint type,uint code,uint v){
        if(type==1)switch(code){
            case 1:return "Vice Air started";
            case 3:return "Radio ready";
            case 4:return "Cutscene hold on";
            case 5:return "Cutscene hold off";
            case 6:return "Music position confirmed";
            case 7:return "Music seek skipped";
            case 8:return "Too little continuous music";
            case 9:return "Playback route changed";
            case 10:return "Host clip started";
            case 11:return "News search requested";
            case 12:return "Radio settings opened";
            case 14:return "In-car music active";
            case 15:return "In-car music inactive";

            case 34:return "Pause menu report selected";
            case 35:return "Host break deferred";
        }
        if(type==2)switch(code){
            case 2:return "Vice Rewind started";
            case 20:return "Rewind started (keyboard)";
            case 21:return "Rewind started (PS4)";
            case 22:return "Rewind started (PS5)";
            case 23:return "Rewind started (gamepad)";

            case 25:return v<=16000?"Rewind released after "+(v/1000.0).ToString("0.0",CultureInfo.InvariantCulture)+" s":null;
            case 26:return "Rewind blocked by protected state";
            case 27:return v<=1000?"Unavailable original traffic vehicles "+v:null;
            case 28:return v<=100000?"Large vertical target steps "+v:null;


            case 31:return v<8?"Vehicle class "+new[]{"unknown","car","bike","plane","helicopter","boat","watercraft","rail"}[v]:null;
            case 32:return "Trail pool stopped";
            case 33:return "Physical trail skipped";
            case 36:return v==1?"Car trail requested":v==2?"Bike trail requested":null;
        }
        return null;
    }
    internal bool Consume(byte[] b,uint pid,uint type){
        if(b==null||b.Length!=Region||type<1||type>2||pid==0||
           BitConverter.ToUInt32(b,0)!=0x31525656||BitConverter.ToUInt32(b,4)!=1||
           BitConverter.ToUInt32(b,8)!=pid||BitConverter.ToUInt32(b,12)!=type||
           (BitConverter.ToUInt32(b,16)&1)!=0)return false;
        ulong start=BitConverter.ToUInt64(b,24);
        if(start>End)return false;
        uint written=BitConverter.ToUInt32(b,20);
        uint use=Math.Min((uint)Capacity,written);
        int before=Rows.Count;
        ulong earliest=End;
        for(uint n=0;n<use;n++){
            int at=32+16*(int)((written-use+n)%Capacity);
            ulong t=BitConverter.ToUInt64(b,at);
            if(t<start||t>End||End-t>60000)continue;
            var label=Label(type,BitConverter.ToUInt32(b,at+8),BitConverter.ToUInt32(b,at+12));
            if(label==null)continue;
            earliest=Math.Min(earliest,t);
            Rows.Add(Tuple.Create(t,label));
        }
        Info+=(type==1?"Vice Air Radio":"Vice Rewind")+"  ·  "+
            (Rows.Count-before).ToString()+" events"+(written>Capacity&&End-earliest<60000?" (buffer full)":"")+"\r\n";
        if(type==1)radioSeen=true;else rewindSeen=true;
        Found++;
        return true;
    }
    bool ReadOne(uint pid,uint product){
        string name=@"Local\ViceReport1-"+pid+"-"+product;
        try {
            using(var file=MemoryMappedFile.OpenExisting(name,MemoryMappedFileRights.Read))
            using(var view=file.CreateViewAccessor(0,Region,MemoryMappedFileAccess.Read)){
                byte[] data=new byte[Region];
                for(int attempt=0;attempt<5;attempt++){
                    uint seq=view.ReadUInt32(16);
                    Thread.MemoryBarrier();
                    if((seq&1)==0 && view.ReadArray<byte>(0,data,0,Region)==Region){
                        Thread.MemoryBarrier();
                        if(view.ReadUInt32(16)==seq&&BitConverter.ToUInt32(data,16)==seq)
                            return Consume(data,pid,product);
                    }
                    Thread.Sleep(2);
                }
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}catch(ArgumentException){}
        return false;
    }
    internal static Snapshot Capture(string[] args){
        ulong end=GetTickCount64(),anchor=0;
        uint pid=0;
        var snap=new Snapshot{End=end};
        if(args.Length==3&&args[0]=="--review"&&uint.TryParse(args[1],out pid)&&pid!=0&&ulong.TryParse(args[2],out anchor)&&anchor<=end&&end-anchor<=60000){
            snap.End=anchor;
            snap.ReadOne(pid,1);snap.ReadOne(pid,2);
        }else if(args.Length==0){
            // Resolve only our explicit telemetry channels, never inspect a game's memory or command line.
            foreach(var name in Runners){
                foreach(var p in Process.GetProcessesByName(name))using(p){
                    var match=new Snapshot{End=end};
                    try{uint id=(uint)p.Id;match.ReadOne(id,1);match.ReadOne(id,2);}catch(InvalidOperationException){}
                    if(match.Found==0)continue;
                    if(snap.Found!=0)return new Snapshot{End=end,Info="Multiple games are active. Open this from the relevant pause menu."};
                    snap=match;
                }
            }
        }
        return snap;
    }
    internal string Timeline(){
        if(Found==0)return Info.Length==0?"No shared session. You can still submit a written report.":Info;
        var sb=new StringBuilder(Info);
        sb.AppendLine("Last 60 seconds · time before opening the report");
        foreach(var row in Rows.OrderBy(x=>x.Item1))
            sb.AppendFormat(CultureInfo.InvariantCulture,"-{0:0.0}s  {1}\r\n",(End-row.Item1)/1000.0,row.Item2);
        if(Rows.Count==0)sb.AppendLine("No tracked events in this window.");
        return sb.ToString().TrimEnd();
    }
}
internal static class ReportImage {
    internal static byte[] ConvertFile(string file){
        var fi=new FileInfo(file);
        if(!fi.Exists||fi.Length>32*1024*1024||fi.Length<20)throw new InvalidDataException("Choose a PNG or JPEG of up to 32 MB.");
        if(new Uri(fi.FullName).IsUnc||(fi.Attributes&FileAttributes.ReparsePoint)!=0)throw new InvalidDataException("Choose a local image file.");
        using(var fs=new FileStream(fi.FullName,FileMode.Open,FileAccess.Read,FileShare.Read))
        using(var src=Image.FromStream(fs,false,true)){
            if((src.RawFormat.Guid!=ImageFormat.Png.Guid&&src.RawFormat.Guid!=ImageFormat.Jpeg.Guid)||
               src.Width<1||src.Height<1||src.Width>12000||src.Height>12000||(long)src.Width*src.Height>55000000)
                throw new InvalidDataException("Choose a PNG or JPEG screenshot up to 55 megapixels.");
            double scale=Math.Min(1,Math.Min(1920.0/src.Width,1080.0/src.Height));
            using(var clean=new Bitmap(Math.Max(1,(int)Math.Round(src.Width*scale)),Math.Max(1,(int)Math.Round(src.Height*scale)),PixelFormat.Format24bppRgb))
            using(var output=new MemoryStream()){
                using(var g=Graphics.FromImage(clean)){
                    g.Clear(Color.Black);
                    g.InterpolationMode=InterpolationMode.HighQualityBicubic;
                    g.DrawImage(src,0,0,clean.Width,clean.Height);
                }
                // Fresh pixels only. The original path and EXIF data never enter the report.
                clean.Save(output,ImageFormat.Png);
                if(output.Length>9*1024*1024)throw new InvalidDataException("Choose a smaller screenshot.");
                return output.ToArray();
            }
        }
    }
}
internal sealed class Review {
    internal readonly string Title,Notes,Timeline,Project,Repo;
    internal readonly byte[] Picture;
    internal readonly string Body;
    internal static readonly string[] Products={"Vice Rewind","Vice Air Radio","Vodka Presence"};
    internal static readonly string[] Repos={"jon2281/Vice-Rewind","jon2281/Vice-Air-Radio","jon2281/Vodka-Presence"};
    internal Review(int project,string title,string notes,string log,byte[] picture){
        if(project<0||project>=Repos.Length)throw new ArgumentOutOfRangeException("project");
        Project=Products[project]; Repo=Repos[project]; Picture=picture;
        Title=Regex.Replace(title,@"[\p{Cc}\p{Cf}\s]+"," ").Trim();
        Notes=notes.Replace("\r\n","\n").Replace("\r","\n").Trim();
        Timeline=log.Trim();
        if(Title.Length<3||Title.Length>100)throw new ArgumentException("Give the issue a short title (3–100 characters).");
        if(Notes.Length<1||Notes.Length>6000)throw new ArgumentException("Tell us what happened (up to 6,000 characters).");
        if(Notes.IndexOf('\0')>=0)throw new ArgumentException("Please remove the invalid text character.");
        Body="### What happened\n\n    "+Notes.Replace("\n","\n    ")+
            (Timeline.Length==0?"":"\n\n### Mod diagnostics\n\n    "+Timeline.Replace("\r","").Replace("\n","\n    "))+"\n";
        if(Body.Length>59000)throw new InvalidOperationException("This report is too long. Save fewer details.");
    }
    static void Add(ZipArchive z,string name,byte[] contents){
        var f=z.CreateEntry(name,CompressionLevel.Optimal);
        f.LastWriteTime=new DateTimeOffset(2001,1,1,0,0,0,TimeSpan.Zero);
        using(var s=f.Open())s.Write(contents,0,contents.Length);
    }
    internal byte[] Zip(bool diagnosticsOnly){
        using(var m=new MemoryStream()){
            using(var z=new ZipArchive(m,ZipArchiveMode.Create,true)){
                if(!diagnosticsOnly)Add(z,"Report.txt",Encoding.UTF8.GetBytes(Project+"\r\n"+Title+"\r\n\r\n"+Notes));
                if(Timeline.Length>0)Add(z,"Timeline.txt",Encoding.UTF8.GetBytes(Timeline));
                if(Picture!=null&&!diagnosticsOnly)Add(z,"Screenshot.png",Picture);
            }
            return m.ToArray();
        }
    }
    internal string Issue(bool includeZip){
        if(!includeZip||Timeline.Length==0)return Body;
        var zipped=Convert.ToBase64String(Zip(true));
        var extra="\n<details><summary>Diagnostic ZIP · same timeline only (Base64)</summary>\n\n"+
            string.Join("\n",Regex.Matches(zipped,".{1,100}").Cast<Match>().Select(m=>"    "+m.Value))+
            "\n\n</details>\n";
        return Body.Length+extra.Length<63500?Body+extra:Body;
    }
    internal System.Collections.Specialized.StringCollection FileDrop(string archive){
        // Only offer the verified ZIP. The original photo, directory and unpacked
        // image must never be copied, even if the player chose a screenshot.
        if(String.IsNullOrEmpty(archive)||!File.Exists(archive)||!Path.IsPathRooted(archive)||
            Path.GetExtension(archive)!=".zip"||new Uri(archive).IsUnc||
            (File.GetAttributes(archive)&FileAttributes.ReparsePoint)!=0)
            throw new IOException("Please save a local report first.");
        var bytes=Zip(false);
        if(new FileInfo(archive).Length!=bytes.Length||!File.ReadAllBytes(archive).SequenceEqual(bytes))
            throw new IOException("The saved file changed. Choose Edit, then Review to create a fresh copy.");
        return new System.Collections.Specialized.StringCollection {archive};
    }
    internal string Save(string root){
        var directory=Path.Combine(root,"Report-"+DateTime.Now.ToString("yyyyMMdd-HHmmss")+"-"+Guid.NewGuid().ToString("N").Substring(0,6));
        Directory.CreateDirectory(directory);
        var path=Path.Combine(directory,Project.Replace(" ","-")+".zip");
        using(var stream=new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
            var bytes=Zip(false);
            stream.Write(bytes,0,bytes.Length);stream.Flush(true);
        }
        using(var z=ZipFile.OpenRead(path)){
            if(z.Entries.Count!=1+(Timeline.Length==0?0:1)+(Picture==null?0:1))throw new IOException("ZIP verification failed.");
        }
        if(Picture!=null)File.WriteAllBytes(Path.Combine(directory,"Screenshot.png"),Picture);
        return path;
    }
}
}
