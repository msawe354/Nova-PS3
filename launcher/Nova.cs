using System;
using System.IO;
using System.Drawing;
using System.Diagnostics;
using System.Windows.Forms;

class Nova : Form {
    static string home = AppDomain.CurrentDomain.BaseDirectory;
    static string engine = Path.Combine(home,"engine","rpcs3.exe");
    static string settings = Path.Combine(home,"nova.local");
    bool ru = true;
    Disc disc;
    Label title, info, state;
    Button lang, browse, play, setup, firmware;
    string L(string a,string b) { return ru ? a : b; }

    T Add<T>(string text,int x,int y,int w,int h,float size) where T:Control,new() {
        var c = new T { Text=text, Left=x, Top=y, Width=w, Height=h,
            Font=new Font("Segoe UI",size,FontStyle.Bold), ForeColor=Color.White };
        var btn=c as Button;
        if(btn!=null) {
            btn.FlatStyle=FlatStyle.Flat;
            btn.FlatAppearance.BorderSize=0;
            btn.BackColor=Color.FromArgb(41,51,79);
            btn.Cursor=Cursors.Hand;
        }
        Controls.Add(c);
        return c;
    }

    void Render() {
        lang.Text=ru?"EN":"RU";
        title.Text=disc==null?L("Выбери игру","Choose a game"):disc.Title;
        info.Text=disc==null?"PS3_GAME  /  PARAM.SFO":disc.Serial+"    •    PS3";
        browse.Text=L("Папка игры","Game folder");
        setup.Text=L("Настройки RPCS3","RPCS3 settings");
        firmware.Text=L("Прошивка","Firmware");
        play.Text=L("Играть  →","Play  →");
        bool exe=File.Exists(engine);
        bool fw=File.Exists(Path.Combine(home,@"engine\dev_flash\sys\external\liblv2.sprx"));
        play.Enabled=disc!=null && exe && fw;
        state.Text=!exe?L("Не найден engine\\rpcs3.exe","Missing engine\\rpcs3.exe"):
            !fw?L("Установи прошивку PS3","Install PS3 firmware"):
            L("Движок  /  RPCS3","Engine  /  RPCS3");
    }

    void Save() {
        try { File.WriteAllLines(settings,new[]{ru?"ru":"en",disc==null?"":disc.Root}); }
        catch(IOException) { state.Text=L("Ошибка сохранения","Cannot save preferences"); }
        catch(UnauthorizedAccessException) { state.Text=L("Нет доступа для записи","Cannot write preferences"); }
    }

    void SelectDisc(string path) {
        try { disc=Disc.Read(path); Render(); Save(); }
        catch(Exception e) { MessageBox.Show(L("Проверь папку игры","Check game folder")+"\n"+e.Message); }
    }

    static void Run(string args) {
        Process.Start(new ProcessStartInfo(engine,args) {
            WorkingDirectory=Path.GetDirectoryName(engine), UseShellExecute=false });
    }
    void StartEngine(string args) {
        try { Run(args); }
        catch(Exception e) { MessageBox.Show(e.Message,"RPCS3"); }
    }

    Nova(string path) {
        Text="NOVA PS3";
        ClientSize=new Size(690,365);
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=false;
        StartPosition=FormStartPosition.CenterScreen;
        BackColor=Color.FromArgb(14,19,34);
        Add<Label>("N O V A    /    PS3",32,30,400,42,16).ForeColor=Color.Turquoise;
        lang=Add<Button>("",588,24,70,40,11);
        title=Add<Label>("",32,104,630,56,25);
        title.AutoEllipsis=true;
        info=Add<Label>("",34,164,620,34,12);
        info.ForeColor=Color.LightSteelBlue;
        play=Add<Button>("",32,225,165,58,14);
        play.BackColor=Color.FromArgb(94,72,220);
        browse=Add<Button>("",207,225,134,58,11);
        setup=Add<Button>("",351,225,170,58,11);
        firmware=Add<Button>("",531,225,127,58,11);
        state=Add<Label>("",32,309,620,34,10);
        state.ForeColor=Color.LightSteelBlue;
        lang.Click+=delegate { ru=!ru; Render(); Save(); };
        browse.Click+=delegate {
            using(var d=new FolderBrowserDialog()) {
                d.Description=L("Папка с PS3_GAME","Folder containing PS3_GAME");
                if(d.ShowDialog()==DialogResult.OK) SelectDisc(d.SelectedPath);
            }
        };
        play.Click+=delegate { StartEngine("--no-gui \""+disc.Root+"\""); };
        setup.Click+=delegate { StartEngine(""); };
        firmware.Click+=delegate {
            using(var d=new OpenFileDialog {Filter="PS3 firmware|*.PUP",InitialDirectory=home})
                if(d.ShowDialog()==DialogResult.OK) StartEngine("--installfw \""+d.FileName+"\"");
        };
        if(File.Exists(settings)) {
            var prefs=File.ReadAllLines(settings);
            if(prefs.Length==2) { ru=prefs[0]!="en"; if(path==null) path=prefs[1]; }
        }
        Activated+=delegate { Render(); };
        Render();
        if(Directory.Exists(path)) SelectDisc(path);
    }

    [STAThread] static void Main(string[] args) {
        Application.EnableVisualStyles();
        Application.Run(new Nova(args.Length>0?args[0]:null));
    }
}
