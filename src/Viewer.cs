using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

internal sealed class Viewer : Form {
    readonly ComboBox methods=new ComboBox();
    readonly Label status=new Label(),summary=new Label();
    readonly TabControl tabs=new TabControl();
    readonly FlowLayoutPanel tools=new FlowLayoutPanel();
    readonly Dictionary<string,PictureBox> views=new Dictionary<string,PictureBox>();
    readonly Dictionary<string,Label> captions=new Dictionary<string,Label>();
    readonly Button folder;
    string first="",second="",reference="",last="";
    bool busy;
    public Viewer(){
        Text="Снимки | Обнаружение изменений";MinimumSize=new Size(850,590);Size=new Size(1120,760);
        StartPosition=FormStartPosition.CenterScreen;Font=new Font("Segoe UI",10);BackColor=Color.White;
        var layout=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=1,RowCount=5,Padding=new Padding(17)};
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute,49));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));layout.RowStyles.Add(new RowStyle(SizeType.Absolute,46));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute,32));Controls.Add(layout);
        var title=new Label{Text="Изменения на космических снимках",Dock=DockStyle.Fill,Font=new Font("Segoe UI",18,FontStyle.Bold),ForeColor=Color.FromArgb(29,68,82)};
        layout.Controls.Add(title);
        tools.AutoSize=true;tools.Dock=DockStyle.Fill;tools.Padding=new Padding(0,0,0,6);layout.Controls.Add(tools);
        ButtonOf("1-й снимок",delegate{Pick("До");});ButtonOf("2-й снимок",delegate{Pick("После");});
        ButtonOf("Эталон…",delegate{Pick("Эталон");});ButtonOf("Снять эталон",delegate{reference="";ClearResults();ShowImage("Эталон",null);});
        ButtonOf("Пример",delegate{Example();});
        methods.DropDownStyle=ComboBoxStyle.DropDownList;methods.Width=215;methods.Items.AddRange(Analysis.Names);
        methods.SelectedIndex=4;tools.Controls.Add(methods);
        var run=ButtonOf("Сравнить",async delegate{
            if(String.IsNullOrEmpty(first)||String.IsNullOrEmpty(second)){status.Text="Для сравнения откройте оба снимка.";return;}
            string dest=Destination("Снимки");if(dest!=null)await ProcessPair(dest);
        });run.BackColor=Color.FromArgb(215,237,228);
        ButtonOf("Контроль 10 пар",async delegate{await Check();});
        folder=ButtonOf("Папка результата",delegate{if(Directory.Exists(last)) Process.Start("explorer.exe","\""+last+"\"");});
        folder.Enabled=false;tabs.Dock=DockStyle.Fill;layout.Controls.Add(tabs);
        foreach(string name in new[]{"До","После","Области","Маска","Разность","Общее поле","После обработки","Эталон"}){
            var tab=new TabPage(name);
            var pic=new PictureBox{Dock=DockStyle.Fill,SizeMode=PictureBoxSizeMode.Zoom,BackColor=Color.FromArgb(238,242,241)};
            var caption=new Label{Dock=DockStyle.Bottom,Height=27,TextAlign=ContentAlignment.MiddleLeft,AutoEllipsis=true};
            tab.Controls.Add(pic);tab.Controls.Add(caption);tabs.TabPages.Add(tab);views[name]=pic;captions[name]=caption;
        }
        summary.Dock=DockStyle.Fill;summary.TextAlign=ContentAlignment.MiddleLeft;layout.Controls.Add(summary);
        status.Dock=DockStyle.Fill;status.AutoEllipsis=true;status.Text="Откройте 2 снимка одной территории или загрузите пример.";layout.Controls.Add(status);
        FormClosing+=delegate(object sender,FormClosingEventArgs e){if(busy){e.Cancel=true;status.Text="Дождитесь окончания обработки."; }};
    }
    Button ButtonOf(string text,EventHandler click){
        var b=new Button{Text=text,AutoSize=true,Height=31,Margin=new Padding(2,2,4,3)};b.Click+=click;tools.Controls.Add(b);return b;
    }
    void ShowImage(string key,string file){
        Image fresh=null;
        if(file!=null) using(var source=Image.FromFile(file)){fresh=new Bitmap(source);}
        var old=views[key].Image;views[key].Image=fresh;if(old!=null)old.Dispose();
        captions[key].Text=file==null?"":Path.GetFileName(file)+"   "+fresh.Width+" × "+fresh.Height;
    }
    void ClearResults(){
        foreach(var k in new[]{"Области","Маска","Разность","Общее поле","После обработки"}) ShowImage(k,null);
        last="";folder.Enabled=false;summary.Text="";
    }
    void Pick(string key){
        using(var d=new OpenFileDialog{Filter="Изображения|*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff|Все файлы|*.*"}){
            if(d.ShowDialog()!=DialogResult.OK)return;
            try{
                ShowImage(key,d.FileName);ClearResults();
                if(key!="Эталон"){reference="";ShowImage("Эталон",null);}
                if(key=="До")first=d.FileName;else if(key=="После")second=d.FileName;else reference=d.FileName;
                SelectTab(key);status.Text="Файл открыт. Для сравнения нажмите «Сравнить».";
            }catch(Exception e){MessageBox.Show(this,e.Message,"Ошибка чтения");}
        }
    }
    void Example(){
        string d=Path.Combine(Analysis.Root,"examples","montpellier");
        try{
            ClearResults();first=Path.Combine(d,"before.png");second=Path.Combine(d,"after.png");reference=Path.Combine(d,"reference.png");
            ShowImage("До",first);ShowImage("После",second);ShowImage("Эталон",reference);
            SelectTab("До");status.Text="Монпелье, Sentinel-2. Загружены 2 даты и авторская маска OSCD.";
        }catch(Exception e){MessageBox.Show(this,e.Message,"Пример");}
    }
    void SelectTab(string key){foreach(TabPage tab in tabs.TabPages) if(tab.Text==key) tabs.SelectedTab=tab;}
    string Destination(string prefix){
        using(var d=new FolderBrowserDialog{Description="Выберите папку. Результат будет записан в отдельную новую подпапку."}){
            if(d.ShowDialog()!=DialogResult.OK)return null;
            return Path.Combine(d.SelectedPath,prefix+"_"+DateTime.Now.ToString("yyyyMMdd_HHmmss_fff"));
        }
    }
    void Working(bool yes){busy=yes;tools.Enabled=!yes;UseWaitCursor=yes;folder.Enabled=!yes&&Directory.Exists(last);}
    async Task ProcessPair(string dest){
        string mode=Analysis.Modes[methods.SelectedIndex];Working(true);status.Text="Сравнение снимков…";
        try{
            var data=await Task.Run(()=>Analysis.Run(first,second,reference,mode,dest));last=dest;
            ShowImage("Области",Path.Combine(dest,"result.png"));ShowImage("Маска",Path.Combine(dest,"mask.png"));
            ShowImage("Разность",Path.Combine(dest,"diff.png"));ShowImage("Общее поле",Path.Combine(dest,"valid.png"));
            ShowImage("После обработки",Path.Combine(dest,"registered.png"));SelectTab("Области");
            string reg=Convert.ToString(data["registration"]);
            var states=new Dictionary<string,string>{{"off","выключено"},{"applied","выполнено"},{"already_aligned","снимки уже совмещены"},{"insufficient_matches","недостаточно совпадений, исходное положение"},{"unreliable_fit","ненадежная оценка, исходное положение"}};
            summary.Text=String.Format("Изменения: {0:N0} пикс. из {1:N0}. Совмещение: {2}.",data["changedPixels"],data["validPixels"],states[reg]);
            if(data.ContainsKey("F1")) summary.Text+=String.Format("   F1 = {0:F3}   IoU = {1:F3}",data["F1"],data["IoU"]);
            else if(reference!="") summary.Text+="   F1 и IoU не определены: обе маски пусты.";
            status.Text="Сохранено: "+dest;
        }catch(Exception e){status.Text="Сравнение не завершено.";MessageBox.Show(this,e.Message,"Сравнение");}finally{Working(false);}
    }
    async Task Check(){
        string dest=Destination("Контроль");if(dest==null)return;Working(true);
        try{
            await Task.Run(()=>Analysis.Control(dest,s=>BeginInvoke((Action)(()=>status.Text="Контроль: "+s))));
            last=dest;status.Text="Протокол: "+Path.Combine(dest,"results.csv");summary.Text="Проверены 10 сцен в 5 режимах. Итоги по общей области записаны в CSV.";
        }catch(Exception e){status.Text="Контроль прерван.";MessageBox.Show(this,e.Message,"Контроль");}finally{Working(false);}
    }
    [STAThread] static int Main(string[] args){
        if(args.Length==2&&args[0]=="--control"){
            try{Analysis.Control(args[1],s=>{});return 0;}catch(Exception e){Console.Error.WriteLine(e.Message);return 1;}
        }
        Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);Application.Run(new Viewer());return 0;
    }
}
