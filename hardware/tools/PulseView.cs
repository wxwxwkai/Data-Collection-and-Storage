using System;
using System.IO.Ports;
using System.Drawing;
using System.Windows.Forms;
using System.Diagnostics;
using System.Collections.Generic;

class PulseView : Form {
    readonly SerialPort port;
    readonly Timer timer = new Timer { Interval = 40 };
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly Queue<PointF> data = new Queue<PointF>();
    string buffer = "", boot = "", state = "正在连接";
    long latest, lastTime;
    int raw;
    bool started;
    PulseView(string name) {
        port = new SerialPort(name,115200) { ReadTimeout=1800, WriteTimeout=500 };
        ClientSize = new Size(960,490);
        MinimumSize = new Size(640,350);
        StartPosition = FormStartPosition.CenterScreen;
        DoubleBuffered = true;
        BackColor = Color.FromArgb(14,28,44);
        Font = new Font("Microsoft YaHei UI",11);
        Text = "实时脉搏波形 · " + name;
        timer.Tick += RefreshData;
        Shown += delegate {
            try {
                port.Open();
                System.Threading.Thread.Sleep(1500);
                port.DiscardInBuffer();
                string[] info = Ask("@C,1,1,HELLO*C470","I,1,1,PLS00001,");
                boot = info[4];
                if(info[7] != "0") throw new Exception("设备正在采集，请先停止原任务");
                Ask("@C,1,4,RATE,100*E1F7","A,1,4,RATE,100,0,");
                started=true;
                Ask("@C,1,3,START*E052","A,1,3,START,100,1,");
                lastTime=clock.ElapsedMilliseconds;
                timer.Start();
            } catch(Exception e) { Fail(e); }
        };
        FormClosed += delegate { ClosePort(); timer.Dispose(); };
    }
    static string Body(string line) {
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
        timer.Stop();
        if(started && port.IsOpen){
            try { Ask("@C,1,7,STOP*422E","A,1,7,STOP,100,0,"); }
            catch { MessageBox.Show("未确认停止，请检查连接并复位开发板。"); }
        }
        started=false;
        port.Dispose();
    }
    void Fail(Exception e){ ClosePort(); state=e.Message; Text="连接已停止 · "+state; Invalidate(); }
    void RefreshData(object sender,EventArgs args){
        try {
            buffer+=port.ReadExisting();
            int pos;
            while((pos=buffer.IndexOf('\n'))>=0){
                string[] f=Body(buffer.Substring(0,pos)).Split(',');
                buffer=buffer.Substring(pos+1);
                if(f.Length!=7 || f[0]!="D" || f[2]!=boot)continue;
                latest=long.Parse(f[4]);
                raw=int.Parse(f[5]);
                lastTime=clock.ElapsedMilliseconds;
                data.Enqueue(new PointF((latest%100000000)/1000f,raw));
                while(data.Count>801)data.Dequeue();
            }
            if(clock.ElapsedMilliseconds-lastTime>2300 || buffer.Length>4096)throw new Exception("数据中断");
            state="实时采集";
            Text="实时脉搏波形 · "+port.PortName+" · ADC "+raw+" · "+latest;
            Invalidate();
        } catch(Exception e){Fail(e);}
    }
    protected override void OnPaint(PaintEventArgs e){
        Graphics g=e.Graphics;
        int w=ClientSize.Width-100,h=ClientSize.Height-130;
        using(Font title=new Font(Font.FontFamily,17,FontStyle.Bold))
            g.DrawString("光学脉搏波形     /     "+state,title,Brushes.White,26,19);
        g.DrawString(port.PortName+"    100 Hz     ADC  "+raw,Font,Brushes.Aquamarine,w-150,28);
        g.TranslateTransform(68,76);
        using(Pen grid=new Pen(Color.FromArgb(44,66,85))){
            for(int i=0;i<=4;i++){
                float y=h*i/4f;
                g.DrawLine(grid,0,y,w,y);
                g.DrawString(Math.Round(4095*(4-i)/4.0).ToString(),Font,Brushes.LightSteelBlue,-54,y-10);
            }
            for(int i=0;i<=8;i++){
                float x=w*i/8f;
                g.DrawLine(grid,x,0,x,h);
                g.DrawString(i==8?"现在":(i-8)+" s",Font,Brushes.LightSteelBlue,x-16,h+10);
            }
        }
        g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
        PointF prev=new PointF(-100,0);
        using(Pen pen=new Pen(Color.Turquoise,2)){
            foreach(PointF pt in data){
                float age=((latest%100000000)/1000f-pt.X+100000)%100000;
                PointF p=new PointF(w*(1-age/8000),h*(1-pt.Y/4095));
                if(p.X>=0 && prev.X>=0 && p.X-prev.X<w*0.0019)g.DrawLine(pen,prev,p);
                prev=p;
            }
        }
    }
    [STAThread] static void Main(string[] args){
        Application.EnableVisualStyles();
        Application.Run(new PulseView(args.Length==0?"COM5":args[0]));
    }
}
