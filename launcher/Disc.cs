using System;
using System.Text;
using System.IO;

class Disc {
    public string Title, Serial, Root;
    public static Disc Read(string path) {
        var root = new DirectoryInfo(path);
        if (root.Name.Equals("PS3_GAME", StringComparison.OrdinalIgnoreCase)) root = root.Parent;
        var game = Path.Combine(root.FullName,"PS3_GAME");
        using (var f = File.OpenRead(Path.Combine(game,"USRDIR","EBOOT.BIN"))) {
            var magic = new BinaryReader(f).ReadUInt32();
            if (magic != 0x00454353 && magic != 0x464c457f) throw new InvalidDataException();
        }
        var disc = new Disc { Root = root.FullName };
        using (var f = File.OpenRead(Path.Combine(game,"PARAM.SFO"))) {
            if (f.Length > 1048576) throw new InvalidDataException();
            var b = new BinaryReader(f);
            if (b.ReadUInt32()!=0x46535000) throw new InvalidDataException();
            b.ReadUInt32();
            long keys=b.ReadUInt32(), data=b.ReadUInt32(), count=b.ReadUInt32();
            if (20+16*count>keys || keys>data || data>f.Length) throw new InvalidDataException();
            for (int i=0;i<count;i++) {
                f.Position=20+i*16;
                long key=keys+b.ReadUInt16();
                if (b.ReadUInt16()!=0x204) continue;
                long len=b.ReadUInt32();
                b.ReadUInt32();
                long value=data+b.ReadUInt32();
                if (key>=data || value+len>f.Length) throw new InvalidDataException();
                f.Position=key;
                string name=Encoding.ASCII.GetString(b.ReadBytes((int)Math.Min(32,data-key))).Split('\0')[0];
                if (name!="TITLE" && name!="TITLE_ID") continue;
                f.Position=value;
                string text=Encoding.UTF8.GetString(b.ReadBytes((int)len)).TrimEnd('\0');
                if (name=="TITLE") disc.Title=text;
                else disc.Serial=text;
            }
        }
        if (String.IsNullOrWhiteSpace(disc.Title)||String.IsNullOrWhiteSpace(disc.Serial))
            throw new InvalidDataException();
        return disc;
    }
}
