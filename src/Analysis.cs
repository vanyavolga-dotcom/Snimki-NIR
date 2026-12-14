using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Web.Script.Serialization;

internal static class Analysis {
    public static readonly string Root=AppDomain.CurrentDomain.BaseDirectory;
    public static readonly string[] Modes={"baseline","orb","pif","cva","combined"};
    public static readonly string[] Names={"Исходный алгоритм","Совмещение ORB + RANSAC","Нормализация PIF","Цветовые различия CVA","ORB + PIF + CVA"};
    static string Quote(string s) { return "\"" + s + "\""; }
    public static Dictionary<string,object> Run(string a,string b,string reference,string mode,string dest) {
        string args=Quote(a)+" "+Quote(b)+" --mode "+mode+" --out "+Quote(dest);
        if(!String.IsNullOrEmpty(reference)) args+=" --reference "+Quote(reference);
        var start=new ProcessStartInfo(Path.Combine(Root,"bin","change_detection.exe"),args);
        start.UseShellExecute=false;start.CreateNoWindow=true;start.RedirectStandardError=true;
        using(var process=Process.Start(start)){
            string error=process.StandardError.ReadToEnd();
            process.WaitForExit();
            if(process.ExitCode!=0) throw new IOException("Обработка прервана. "+error.Trim());
        }
        return new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(Path.Combine(dest,"report.json")));
    }
    static byte[] Pixels(string path){
        using(var source=new Bitmap(path))
        using(var bmp=source.Clone(new Rectangle(0,0,source.Width,source.Height),PixelFormat.Format24bppRgb)){
            var data=bmp.LockBits(new Rectangle(0,0,bmp.Width,bmp.Height),ImageLockMode.ReadOnly,PixelFormat.Format24bppRgb);
            try{
                byte[] result=new byte[bmp.Width*bmp.Height],row=new byte[bmp.Width*3];
                for(int y=0;y<bmp.Height;y++){
                    Marshal.Copy(IntPtr.Add(data.Scan0,y*data.Stride),row,0,row.Length);
                    for(int x=0;x<bmp.Width;x++) result[y*bmp.Width+x]=row[3*x];
                }
                return result;
            }finally{bmp.UnlockBits(data);}
        }
    }
    static string Num(double top,double bottom){
        return bottom==0?"":(top/bottom).ToString("F8",CultureInfo.InvariantCulture);
    }
    static string Counts(long[] v){
        return String.Join(";",v.Select(n=>n.ToString(CultureInfo.InvariantCulture)))+";"+Num(2*v[0],2*v[0]+v[1]+v[2])+";"+Num(v[0],v[0]+v[1]+v[2]);
    }
    public static void Control(string dest,Action<string> progress){
        dest=Path.GetFullPath(dest);
        if(Directory.Exists(dest)||File.Exists(dest)) throw new IOException("Для протокола нужна новая папка.");
        Directory.CreateDirectory(Path.GetDirectoryName(dest));
        string stage=Path.Combine(Path.GetDirectoryName(dest),".control-"+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(stage);
        try{
            var lines=new List<string>{"scene;mode;tp;fp;fn;tn;F1;IoU"};
            var sums=Modes.ToDictionary(k=>k,k=>new long[4]);
            string examples=Path.Combine(Root,"examples");
            string[] cities=File.ReadAllLines(Path.Combine(examples,"test.txt"))[0].Trim().Split(',');
            foreach(string city in cities){
                string src=Path.Combine(examples,city),d=Path.Combine(stage,city);
                string a=Path.Combine(src,"before.png"),b=Path.Combine(src,"after.png"),refFile=Path.Combine(src,"reference.png");
                foreach(string mode in Modes){
                    progress(city+" / "+Names[Array.IndexOf(Modes,mode)]);
                    Run(a,b,refFile,mode,Path.Combine(d,mode));
                }
                byte[] truth=Pixels(refFile);
                byte[] valid=Enumerable.Repeat((byte)255,truth.Length).ToArray();
                foreach(string mode in Modes){
                    byte[] v=Pixels(Path.Combine(d,mode,"valid.png"));
                    for(int i=0;i<valid.Length;i++) valid[i]&=v[i];
                }
                foreach(string mode in Modes){
                    byte[] mask=Pixels(Path.Combine(d,mode,"mask.png"));
                    long[] v=new long[4];
                    for(int i=0;i<valid.Length;i++) if(valid[i]!=0){
                        int k=mask[i]!=0?(truth[i]!=0?0:1):(truth[i]!=0?2:3);v[k]++;
                    }
                    for(int k=0;k<4;k++) sums[mode][k]+=v[k];
                    lines.Add(city+";"+mode+";"+Counts(v));
                }
            }
            foreach(string m in Modes) lines.Add("TOTAL;"+m+";"+Counts(sums[m]));
            File.WriteAllLines(Path.Combine(stage,"results.csv"),lines,new UTF8Encoding(true));
            Directory.Move(stage,dest);
        }finally{if(Directory.Exists(stage)) Directory.Delete(stage,true);}
    }
}
