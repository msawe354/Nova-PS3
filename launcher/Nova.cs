using System;
using System.IO;
using System.Drawing;
using System.Diagnostics;
using System.Windows.Forms;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;

class Nova : Form {
    static readonly string home=AppDomain.CurrentDomain.BaseDirectory;
    static readonly string prefs=Path.Combine(home,"nova.local");
    readonly List<Disc> games=new List<Disc>();
    readonly ListBox library=new ListBox();
    readonly PictureBox art=new PictureBox();
    readonly Color panel=Color.FromArgb(28,35,56);
    readonly Color mint=Color.FromArgb(87,233,199);
    Label headline,title,serial,status,section;
    Button lang,add,remove,boot,gpu,elf,check;
    bool ru=true, busy;
    Disc Current { get { return library.SelectedIndex<0?null:games[library.SelectedIndex]; } }
    string L(string a,string b) {return ru?a:b;}

    T Place<T>(T c,int x,int y,int w,int h,float size) where T:Control {
        c.SetBounds(x,y,w,h);
        c.Font=new Font("Segoe UI",size,FontStyle.Bold);
        c.ForeColor=Color.White;
        var b=c as Button;
        if(b!=null) {
            b.FlatStyle=FlatStyle.Flat;
            b.FlatAppearance.BorderSize=0;
            b.BackColor=panel;
            b.Cursor=Cursors.Hand;
        }
        Controls.Add(c);
        return c;
    }
    void Labels() {
        lang.Text=ru?"EN":"RU";
        section.Text=L("БИБЛИОТЕКА","LIBRARY")+"   /   "+games.Count;
        headline.Text=L("ИГРА НА ДИСКЕ","DISC GAME");
        add.Text=L("+  Добавить игру","+  Add game");
        remove.Text=L("Убрать из списка","Remove from list");
        boot.Text=L("Запустить диск","Boot disc");
        check.Text=L("Проверить игру","Check game");
        gpu.Text=L("Тест Vulkan","Vulkan test");
        elf.Text=L("Открыть ELF / SELF","Open ELF / SELF");
        title.Text=Current==null?L("Добавь игру","Add a game"):Current.Title;
        serial.Text=Current==null?"PS3_GAME":Current.Serial+"    /    Blu-ray";
        check.Enabled=boot.Enabled=remove.Enabled=Current!=null && !busy;
        gpu.Enabled=elf.Enabled=add.Enabled=lang.Enabled=library.Enabled=!busy;
    }
    void ShowGame() {
        Labels();
        if(art.Image!=null) { var old=art.Image; art.Image=null; old.Dispose(); }
        status.Text=L("Выбери папку с PS3_GAME или запусти ELF.","Choose a PS3_GAME folder or run an ELF.");
        if(Current==null) return;
        status.Text=L("Поддерживаются тестовые ELF и открытые SELF без сжатия.",
                      "Supports test ELF and plain uncompressed SELF files.");
        foreach(var name in new[]{"PIC1.PNG","ICON0.PNG"}) {
            try {
                var file=new FileInfo(Path.Combine(Current.Root,"PS3_GAME",name));
                if(!file.Exists || file.Length>16777216) continue;
                using(var img=Image.FromFile(file.FullName)) {
                    if(img.Width>4096 || img.Height>4096) continue;
                    art.Image=new Bitmap(img);
                }
                break;
            } catch(ArgumentException) {} catch(IOException) {} catch(OutOfMemoryException) {}
        }
    }
    void Save() {
        try { File.WriteAllLines(prefs,new[]{ru?"ru":"en"}.Concat(games.Select(d=>d.Root))); }
        catch(Exception e) {status.Text=e.Message;}
    }
    void Import(string path) {
        try {
            Disc d=Disc.Read(path);
            int i=games.FindIndex(g=>String.Equals(g.Root,d.Root,StringComparison.OrdinalIgnoreCase));
            if(i<0) {
                i=games.Count;
                games.Add(d);
                library.Items.Add(d.Title);
            }
            library.SelectedIndex=i;
        } catch(Exception e) {status.Text=e.Message;}
    }
    void ShowReport(string report) {
        using(var dialog=new Form()) {
            dialog.Text=L("Проверка импортов","Import check")+"  /  "+Current.Serial;
            dialog.StartPosition=FormStartPosition.CenterParent;
            dialog.ClientSize=new Size(880,540);
            dialog.MinimumSize=new Size(550,360);
            dialog.BackColor=BackColor;
            var info=new Label {Dock=DockStyle.Top, Height=58, Padding=new Padding(12,10,8,0),
                ForeColor=mint, Text=status.Text+Environment.NewLine+
                    L("HLE — функции ядра. LLE — гостевой код. missing — нет обработчика. invalid — неверный адрес.",
                      "HLE = host functions. LLE = guest code. missing = no handler. invalid = bad address.")};
            var details=new TextBox {Dock=DockStyle.Fill, ReadOnly=true, Multiline=true,
                WordWrap=false, ScrollBars=ScrollBars.Both, BackColor=panel, ForeColor=Color.White,
                Font=new Font("Consolas",10), Text=report.Replace("\r","").Replace("\n",Environment.NewLine)};
            dialog.Controls.Add(details);
            dialog.Controls.Add(info);
            dialog.Shown+=delegate {details.Select(0,0);};
            dialog.ShowDialog(this);
        }
    }
    async void Run(string mode,string file) {
        if(busy) return;
        busy=true;
        Labels();
        status.Text=L("Выполняется…","Running…");
        try {
            var start=new ProcessStartInfo(Path.Combine(home,mode=="vk"?"NovaVulkan.exe":"nova.exe")) {
                WorkingDirectory=home, UseShellExecute=false,CreateNoWindow=true,
                RedirectStandardOutput=true, RedirectStandardError=true,
                StandardOutputEncoding=System.Text.Encoding.UTF8,
                Arguments=mode=="vk"?"":mode+" \""+file+"\"" };
            if(mode=="--boot") {
                start.EnvironmentVariables["NOVA_WINDOW"]="1";
                start.EnvironmentVariables["NOVA_AUDIO"]="1";
                if(!start.EnvironmentVariables.ContainsKey("NOVA_KEYBOARD"))
                    start.EnvironmentVariables["NOVA_KEYBOARD"]="1";
                start.EnvironmentVariables["NOVA_LANG"]=ru?"ru":"en";
                if(!start.EnvironmentVariables.ContainsKey("NOVA_DISC_BUDGET"))
                    start.EnvironmentVariables["NOVA_DISC_BUDGET"]="500000000";
                status.Text=L("Запуск игры. Окно Vulkan откроется после первой отрисовки.",
                              "Starting game. The Vulkan window opens after the first draw.");
            }
            using(var p=Process.Start(start)) {
                var output=p.StandardOutput.ReadToEndAsync();
                var errors=p.StandardError.ReadToEndAsync();
                await Task.Run(()=>p.WaitForExit());
                string result=((await output)+" "+(await errors)).Trim();
                if(p.ExitCode==4 && mode!="vk")
                    result=L("Зашифрованный SELF. Исполнение остановлено до запуска PPU.",
                             "Encrypted SELF. Execution stopped before PPU startup.");
                if(mode=="--check") {
                    status.Text=p.ExitCode==0 ? L("Все статические импорты найдены. Запуск не проверялся.","Static imports resolved. Execution untested.") :
                        p.ExitCode==3 ? L("Найдены проблемы с импортами. Игра не запускалась.","Import issues found. Game was not started.") :
                        L("Проверка не завершена.","Check incomplete.");
                    ShowReport(result);
                } else status.Text=result.Replace("\r","").Replace("\n","   ");
            }
        } catch(Exception e) {status.Text=e.Message;}
        finally {busy=false; Labels();}
    }

    Nova(string path) {
        Text="NOVA PS3";
        ClientSize=new Size(1000,630);
        StartPosition=FormStartPosition.CenterScreen;
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=false;
        BackColor=Color.FromArgb(13,17,30);
        Place(new Label{Text="N O V A    /    PS3"},28,26,300,42,17).ForeColor=mint;
        check=Place(new Button(),380,20,165,42,10);
        gpu=Place(new Button(),555,20,155,42,10);
        elf=Place(new Button(),720,20,170,42,10);
        lang=Place(new Button(),900,20,72,42,10);
        section=Place(new Label(),28,98,250,28,10);
        Place(library,28,136,245,320,11);
        library.BackColor=panel;
        library.BorderStyle=BorderStyle.None;
        library.HorizontalScrollbar=true;
        add=Place(new Button(),28,472,245,46,11);
        remove=Place(new Button(),28,526,245,40,10);
        art.BackColor=panel;
        art.SizeMode=PictureBoxSizeMode.Zoom;
        Place(art,301,90,671,377,10);
        headline=Place(new Label(),301,480,250,23,9);
        headline.ForeColor=mint;
        title=Place(new Label{AutoEllipsis=true},300,505,455,40,19);
        serial=Place(new Label(),301,549,440,25,10);
        boot=Place(new Button(),764,500,208,52,12);
        boot.BackColor=Color.FromArgb(94,72,220);
        status=Place(new Label{AutoEllipsis=true},28,584,944,38,10);
        status.ForeColor=Color.LightSteelBlue;
        library.SelectedIndexChanged+=delegate {ShowGame();};
        lang.Click+=delegate {ru=!ru;ShowGame();Save();};
        add.Click+=delegate {
            using(var d=new FolderBrowserDialog{Description=L("Папка с PS3_GAME","Game folder")})
                if(d.ShowDialog()==DialogResult.OK) {Import(d.SelectedPath);Save();}
        };
        remove.Click+=delegate {
            int i=library.SelectedIndex;
            library.SelectedIndex=-1;
            library.Items.RemoveAt(i);
            games.RemoveAt(i);
            if(games.Count>0) library.SelectedIndex=0;
            ShowGame();Save();
        };
        gpu.Click+=delegate {Run("vk","");};
        check.Click+=delegate {Run("--check",Current.Root);};
        boot.Click+=delegate {Run("--boot",Current.Root);};
        elf.Click+=delegate {
            using(var d=new OpenFileDialog{InitialDirectory=home,Filter="PPU ELF / SELF|*.elf;*.self;*.bin|All|*.*"})
                if(d.ShowDialog()==DialogResult.OK) Run("--elf",d.FileName);
        };
        if(File.Exists(prefs)) {
            var rows=File.ReadAllLines(prefs);
            if(rows.Length>0) ru=rows[0]!="en";
            foreach(var row in rows.Skip(1)) if(Directory.Exists(row)) Import(row);
        }
        if(path!=null) {Import(path);Save();}
        ShowGame();
    }
    [STAThread] static void Main(string[] args) {
        Application.EnableVisualStyles();
        Application.Run(new Nova(args.Length>0?args[0]:null));
    }
}
