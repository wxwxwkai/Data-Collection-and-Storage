using System;
using System.IO.Ports;
using System.Drawing;
using System.Windows.Forms;
using System.Diagnostics;
using System.IO;

class PulseView : Form {
    readonly SerialPort port;
    readonly Timer timer = new Timer { Interval = 40 };
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly PulseAnalysis signal = new PulseAnalysis();
    readonly string folder=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"PulseView","Records");
    readonly Button save=new Button(), open=new Button();
    StreamWriter file;
    string fw="", filename="";
    int rows;
    readonly Font heading=new Font("Microsoft YaHei UI",14,FontStyle.Bold,GraphicsUnit.Pixel);
    readonly Font number=new Font("Segoe UI",36,FontStyle.Bold,GraphicsUnit.Pixel);
    string buffer = "", boot = "", state = "正在连接";
    long latest, lastTime;
    int raw;
    bool started;
    PulseView(string name) {
        port = new SerialPort(name,115200) { ReadTimeout=1800, WriteTimeout=500 };
        ClientSize = new Size(1020,650);
        MinimumSize = new Size(860,540);
        StartPosition = FormStartPosition.CenterScreen;
        DoubleBuffered = true;
        BackColor = Color.FromArgb(14,28,44);
        AutoScaleMode=AutoScaleMode.None;
        Font = new Font("Microsoft YaHei UI",14,GraphicsUnit.Pixel);
        save.Text="保存 CSV";
        open.Text="打开目录";
        int x=ClientSize.Width-234;
        foreach(Button b in new[]{save,open}){
            b.SetBounds(x,ClientSize.Height-50,100,34);
            x+=110;
            b.Anchor=AnchorStyles.Right|AnchorStyles.Bottom;
            b.FlatStyle=FlatStyle.Flat;
            b.ForeColor=Color.Aquamarine;
            b.BackColor=Color.FromArgb(22,50,69);
            Controls.Add(b);
        }
        save.Enabled=false;
        save.Click+=delegate{ToggleSave();};
        open.Click+=delegate{
            try {Directory.CreateDirectory(folder); Process.Start("explorer.exe","\u0022"+folder+"\u0022");}
            catch(Exception ex){MessageBox.Show(ex.Message);}
        };
        Text = "实时脉搏波形 · " + name;
        timer.Tick += RefreshData;
        Shown += delegate {
            try {
                port.Open();
                System.Threading.Thread.Sleep(1500);
                port.DiscardInBuffer();
                string[] info = Ask("@C,1,1,HELLO*C470","I,1,1,PLS00001,");
                boot = info[4]; fw=info[5];
                if(info[7] != "0") throw new Exception("设备正在采集，请先停止原任务");
                Ask("@C,1,4,RATE,100*E1F7","A,1,4,RATE,100,0,");
                started=true;
                Ask("@C,1,3,START*E052","A,1,3,START,100,1,");
                lastTime=clock.ElapsedMilliseconds;
                state="实时采集"; save.Enabled=true; timer.Start(); ToggleSave();
            } catch(Exception e) { Fail(e); }
        };
        FormClosed += delegate { ClosePort(); timer.Dispose(); heading.Dispose(); number.Dispose(); };
    }
    internal static string Body(string line) {
        int p=line.IndexOf('*');
        if(!line.StartsWith("@") || p<2 || p+5!=line.Length) return "";
        int crc=65535;
        for(int i=1;i<p;i++){
            crc ^= line[i]<<8;
            for(int j=0;j<8;j++) crc=((crc<<1)^((crc&32768)!=0?4129:0))&65535;
        }
        return crc.ToString("X4")==line.Substring(p+1)?line.Substring(1,p-1):"";
    }
    string[] Ask(string cmd,string prefix) {
        port.WriteLine(cmd);
        long end=clock.ElapsedMilliseconds+2500;
        while(clock.ElapsedMilliseconds<end){
            string b=Body(port.ReadLine());
            if(b.StartsWith(prefix))return b.Split(',');
            if(b.StartsWith("N,"))throw new Exception(b);
        }
        throw new Exception("设备未应答");
    }
    void ClosePort(){
        timer.Stop(); save.Enabled=false; signal.Reset("已停止"); EndSave();
        if(started && port.IsOpen){
            try { Ask("@C,1,7,STOP*422E","A,1,7,STOP,100,0,"); }
            catch { MessageBox.Show("未确认停止，请检查连接并复位开发板。"); }
        }
        started=false;
        port.Dispose();
    }
    void Fail(Exception e){ ClosePort(); state=e.Message; Text="连接已停止 · "+state; Invalidate(); }

    void EndSave(){
        StreamWriter old=file;
        file=null; save.Text="保存 CSV";
        if(old!=null)try{old.Dispose();}catch(Exception ex){filename="保存失败";MessageBox.Show(ex.Message);}
    }
    void ToggleSave(){
        if(file!=null){EndSave();return;}
        try {
            Directory.CreateDirectory(folder);
            filename="PLS00001_"+DateTime.Now.ToString("yyyyMMdd_HHmmss_fff")+".csv";
            file=new StreamWriter(new FileStream(Path.Combine(folder,filename),FileMode.CreateNew,FileAccess.Write,FileShare.Read));
            rows=0;
            file.WriteLine("device,firmware,boot,seq,device_us,raw_adc,flag");
            file.Flush();
            save.Text="停止保存";
        } catch(Exception ex){EndSave(); filename="保存失败"; MessageBox.Show(ex.Message);}
    }
    void Receive(string line){
        string[] f=Body(line).Split(',');
        if(f.Length<3 || f[1]!="1" || (f[0]!="S" && f[0]!="D"))return;
        if(f[2]!=boot)throw new Exception("设备已重启，请重新连接");
        if(f[0]=="S"){
            if(f.Length!=8)return;
            if(f[4]!="100" || f[5]!="1") throw new Exception("采集配置已改变");
            if(f[7]!="0")signal.Reset("设备故障");
            return;
        }
        uint seq;
        long us;
        int value;
        if(f.Length!=7 || !uint.TryParse(f[3],out seq) || !long.TryParse(f[4],out us) || us<0 ||
           !int.TryParse(f[5],out value) || value<0 || value>4095 ||
           f[6]!=(value==0?"1":value==4095?"2":"0"))return;
        latest=us; raw=value;
        lastTime=clock.ElapsedMilliseconds;
        signal.Add(seq,us,value);
        if(file!=null)try{
            file.WriteLine("PLS00001,"+fw+","+boot+","+seq+","+us+","+raw+","+f[6]);
            if(++rows%100==0)file.Flush();
        }catch(Exception ex){EndSave();filename="写入失败"; MessageBox.Show(ex.Message);}
    }
    void RefreshData(object sender,EventArgs args){
        try {
            buffer+=port.ReadExisting();
            int pos;
            while((pos=buffer.IndexOf('\n'))>=0){
                string line=buffer.Substring(0,pos);
                buffer=buffer.Substring(pos+1);
                Receive(line);
            }
            long age=clock.ElapsedMilliseconds-lastTime;
            if(age>400)signal.Reset("等待数据");
            if(age>2300 || buffer.Length>4096)throw new Exception("数据中断");
            Text="实时脉搏波形 · "+port.PortName+" · ADC "+raw+" · "+latest;
            Invalidate();
        } catch(Exception e){Fail(e);}
    }
    void Chart(Graphics g,int top,int height,bool filtered){
        int left=65,width=ClientSize.Width-100;
        Color color=filtered ? Color.Turquoise : Color.FromArgb(124,184,255);
        using(var brush=new SolidBrush(color))
            g.DrawString(filtered?"平滑波形    /    7 点移动平均":"原始波形    /    ADC",heading,brush,25,top-26);
        if(filtered)g.DrawString("●  参与计算的主峰",Font,Brushes.Gold,left+width-142,top-26);
        using(Pen grid=new Pen(Color.FromArgb(41,65,86))){
            for(int i=0;i<=4;i++){
                float y=top+height*i/4f;
                g.DrawLine(grid,left,y,left+width,y);
                g.DrawString(Math.Round(4095*(4-i)/4.0).ToString(),Font,Brushes.LightSteelBlue,15,y-9);
            }
            for(int i=0;i<=8;i++){
                float x=left+width*i/8f;
                g.DrawLine(grid,x,top,x,top+height);
                if(filtered)g.DrawString(i==8?"现在":(i-8)+" s",Font,Brushes.LightSteelBlue,x-15,top+height+6);
            }
        }
        PointF prev=PointF.Empty;
        using(Pen pen=new Pen(color,1.9f)){
            foreach(var s in signal.Trace){
                float x=left+width*(1-(latest-s.Us)/8000000f);
                float y=top+height*(1-(float)(filtered?s.Smooth:s.Raw)/4095);
                PointF point=new PointF(x,y);
                if(!s.Break && !prev.IsEmpty)g.DrawLine(pen,prev,point);
                if(filtered && s.Peak)g.FillEllipse(Brushes.Gold,x-4,y-4,8,8);
                prev=point;
            }
        }
    }
    protected override void OnPaint(PaintEventArgs e){
        Graphics g=e.Graphics;
        g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
        int w=ClientSize.Width,h=ClientSize.Height;
        string bpm=signal.Bpm.HasValue ? signal.Bpm.Value.ToString("0") : "—";
        g.DrawString("光学脉率估算   /   BPM",heading,Brushes.LightSteelBlue,23,14);
        g.DrawString(bpm,number,Brushes.Aquamarine,21,31);
        g.DrawString("信号质量",heading,Brushes.LightSteelBlue,220,14);
        g.DrawString(signal.Quality,heading,signal.Bpm.HasValue?Brushes.Aquamarine:Brushes.Gold,220,43);
        g.DrawString("分析窗口   /   6 秒",heading,Brushes.LightSteelBlue,400,14);
        g.DrawString((signal.Count/100.0).ToString("0.0")+" 秒    ·    ADC "+raw,heading,Brushes.White,400,43);
        g.DrawString(port.PortName+"    100 Hz    固件 "+fw,heading,Brushes.LightSteelBlue,w-242,14);
        g.DrawString(timer.Enabled?state:"未采集",heading,Brushes.White,w-242,43);
        if(!timer.Enabled){g.DrawString(state,Font,Brushes.Gold,25,100);return;}
        int height=(h-265)/2;
        Chart(g,122,height,false);
        Chart(g,122+height+48,height,true);
        g.DrawString((file!=null?"正在保存":"未在保存")+"    "+filename+"    "+rows+" 条",Font,Brushes.LightSteelBlue,22,h-54);
        g.DrawString("仅供教学观察    ·    信号不足时请检查探头，保持手指静止",Font,Brushes.LightSteelBlue,22,h-31);
    }
    // 枚举只用于展示，不逐个打开端口或发送探测命令。
    static string ChooseBluetoothPort(){
        using(Form dialog=new Form()){
            dialog.Text="蓝牙串口 · PulseView";
            dialog.StartPosition=FormStartPosition.CenterScreen;
            dialog.FormBorderStyle=FormBorderStyle.FixedDialog;
            dialog.MaximizeBox=false;
            dialog.MinimizeBox=false;
            dialog.ClientSize=new Size(500,180);
            dialog.Font=new Font("Microsoft YaHei UI",15,GraphicsUnit.Pixel);
            Label hint=new Label{Text="请先配对 Pulse-PLS00001，再选择 Windows 分配的传出 COM 口。\n列表包含所有串口，不能仅凭端口号判断设备。"};
            hint.SetBounds(18,16,465,55);
            ComboBox ports=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList};
            ports.SetBounds(18,82,300,32);
            Button refresh=new Button{Text="刷新列表"};
            refresh.SetBounds(334,80,145,32);
            Button start=new Button{Text="连接并采集",Enabled=false,DialogResult=DialogResult.OK};
            start.SetBounds(334,128,145,34);
            ports.SelectedIndexChanged+=delegate{start.Enabled=ports.SelectedIndex>=0;};
            refresh.Click+=delegate{
                start.Enabled=false;
                ports.Items.Clear();
                try { ports.Items.AddRange(SerialPort.GetPortNames()); }
                catch(Exception ex){ MessageBox.Show(ex.Message); }
            };
            dialog.Controls.AddRange(new Control[]{hint,ports,refresh,start});
            dialog.Shown+=delegate{refresh.PerformClick();};
            return dialog.ShowDialog()==DialogResult.OK ? (string)ports.SelectedItem : null;
        }
    }
    [STAThread] static void Main(string[] args){
        Application.EnableVisualStyles();
        string port=args.Length==0?"COM5":args[0];
        if(port=="--bluetooth")port=ChooseBluetoothPort();
        if(port!=null)Application.Run(new PulseView(port));
    }
}
