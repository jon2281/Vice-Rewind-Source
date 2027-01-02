// GitHub is never contacted by the game. Desktop actions require a reviewed snapshot.
using System;
using System.Diagnostics;
using System.Globalization;
using System.Linq;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
namespace ViceReports {
internal static class Publish {
    internal static readonly string Cli=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"GitHub CLI","gh.exe");
    static string Quote(string text){
        if(text.IndexOfAny(new[]{'\r','\n','\0'})>=0)throw new ArgumentException("Invalid argument.");
        var s=new StringBuilder("\"");int escapes=0;
        foreach(char c in text){
            if(c=='\\'){escapes++;continue;}
            if(c=='"')s.Append('\\',2*escapes+1);else s.Append('\\',escapes);
            escapes=0;s.Append(c);
        }
        return s.Append('\\',2*escapes).Append('"').ToString();
    }
    internal static string Draft(Review data,string body,out bool clipboard){
        string root="https://github.com/"+data.Repo+"/issues/new?title="+Uri.EscapeDataString(data.Title);
        string url=body.Length<1750?root+"&body="+Uri.EscapeDataString(body):"";
        clipboard=url.Length==0||url.Length>1800;
        return clipboard?root:url;
    }
    internal static bool Eligible(bool consent,bool reviewing,bool busy,bool sent){
        return consent&&reviewing&&!busy&&!sent;
    }
    internal static string Arguments(Review r){
        return "issue create --repo github.com/"+r.Repo+" --title="+Quote(r.Title)+" --body-file -"+
            (r.Picture==null?"":" --attach Screenshot.png");
    }
    internal static bool ExpectedUrl(string url,Review r){
        return Regex.IsMatch(url,@"\Ahttps://github\.com/"+Regex.Escape(r.Repo)+@"/issues/[1-9][0-9]*\z");
    }
    internal static string Send(Review data,string body,string archive,bool consent){
        if(!consent||!File.Exists(Cli)||!File.Exists(archive))throw new InvalidOperationException("Save and approve your review first.");
        string dir=Path.GetDirectoryName(archive);
        if(!File.ReadAllBytes(archive).SequenceEqual(data.Zip(false)))
            throw new IOException("The saved ZIP changed. Make a new review.");
        if(data.Picture!=null&&!File.ReadAllBytes(Path.Combine(dir,"Screenshot.png")).SequenceEqual(data.Picture))
            throw new IOException("Screenshot changed. Choose it again.");
        var psi=new ProcessStartInfo(Cli,Arguments(data)){
            WorkingDirectory=dir,UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true};
        // No bundled access keys. Only the player's own previously signed-in CLI is used.
        foreach(string s in new[]{"GH_TOKEN","GITHUB_TOKEN","GH_ENTERPRISE_TOKEN","GITHUB_ENTERPRISE_TOKEN","GH_DEBUG","GH_REPO","GH_CONFIG_DIR"})psi.EnvironmentVariables.Remove(s);
        psi.EnvironmentVariables["GH_HOST"]="github.com";
        psi.EnvironmentVariables["GH_PROMPT_DISABLED"]="1";
        psi.EnvironmentVariables["GH_NO_UPDATE_NOTIFIER"]="1";
        psi.EnvironmentVariables["GH_NO_EXTENSION_UPDATE_NOTIFIER"]="1";
        using(var p=Process.Start(psi)){
            var output=p.StandardOutput.ReadToEndAsync();var err=p.StandardError.ReadToEndAsync();
            byte[] utf=Encoding.UTF8.GetBytes(body);
            p.StandardInput.BaseStream.Write(utf,0,utf.Length);p.StandardInput.Close();
            if(!p.WaitForExit(60000))
                throw new IOException("No confirmation from GitHub. Check your issues before trying again.");
            var line=output.Result.Trim().Split('\n').Last().Trim();
            if(p.ExitCode!=0||!ExpectedUrl(line,data))
                throw new IOException("No confirmed post. Check your issues first. If needed, use the browser with your saved ZIP.");
            return line;
        }
    }
}
}
