using System;
using System.Collections.Generic;

// 仅供 100 Hz 实板预览。使用设备时钟，界面刷新速度不参与计算。
internal sealed class PulseAnalysis {
    internal sealed class Sample {
        public long Us;
        public uint Seq;
        public int Raw;
        public double Smooth;
        public bool Peak, Break;
    }
    internal readonly List<Sample> Trace = new List<Sample>();
    internal double? Bpm;
    internal string Quality = "等待数据";
    internal int Count;
    internal const int Window = 600;
    bool gap = true;
    int weak;
    public void Reset(string reason) {
        Bpm = null;
        Quality = reason;
        Count = weak = 0;
        gap = true;
        foreach(var p in Trace) p.Peak = false;
    }
    public void Add(uint seq,long us,int raw) {
        Sample prev = Trace.Count==0 ? null : Trace[Trace.Count-1];
        if(prev!=null && (seq!=unchecked(prev.Seq+1) || us-prev.Us<8000 || us-prev.Us>12000))
            Reset("采样间断");
        if(prev!=null && us<=prev.Us) Trace.Clear();
        bool jump = !gap && prev!=null && Math.Abs(raw-prev.Raw)>650;
        Sample p = new Sample{Us=us,Seq=seq,Raw=raw,Break=gap};
        Trace.Add(p);
        gap=false;
        while(Trace.Count>900 || us-Trace[0].Us>8000000) Trace.RemoveAt(0);
        int n=Trace.Count;
        Count=Math.Min(Count+1,Math.Min(n,Window));
        int k=Math.Min(7,Count);
        for(int j=1;j<=k;j++) p.Smooth+=Trace[n-j].Raw/(double)k;
        if(raw==0 || raw==4095 || jump) { Reset("削顶或突变"); return; }
        // 近期幅度消失时立即撤销旧结果，恢复时从新段开始预热。
        if(Count>=85){
            double lo=p.Smooth,hi=lo;
            for(int i=n-85;i<n;i++){lo=Math.Min(lo,Trace[i].Smooth);hi=Math.Max(hi,Trace[i].Smooth);}
            if(hi-lo<95) { Reset("信号不足"); return; }
        }
        if(Count>=30 && n>=31){
            double delta=Math.Abs(p.Smooth-Trace[n-2].Smooth);
            weak=delta<1.6 ? weak+1 : 0;
            if(weak>=45){Reset("信号过平");return;}
        }
        if(Count<Window){if(Count>=85) Quality="预热中";return;}
        if(seq%10==0) Evaluate();
    }
    void Evaluate(){
        Bpm=null;
        foreach(var p in Trace) p.Peak=false;
        int n=Trace.Count, start=n-Window;
        double[] sums=new double[Window+1], ac=new double[Window];
        double power=0,noise=0;
        for(int i=0;i<Window;i++) sums[i+1]=sums[i]+Trace[start+i].Smooth;
        for(int i=0;i<Window;i++){
            int l=Math.Max(0,i-100),r=Math.Min(Window,i+101);
            Sample s=Trace[start+i];
            ac[i]=s.Smooth-(sums[r]-sums[l])/(r-l);
            power+=ac[i]*ac[i];
            if(i>0) noise+=Math.Pow(s.Raw-Trace[start+i-1].Raw,2);
        }
        double rms=Math.Sqrt(power/Window);
        if(rms<40){Quality="信号不足";return;}
        if(noise>power*0.64){Quality="噪声较大";return;}
        List<int> peaks=new List<int>();
        for(int i=5;i<Window-4;i++){
            if(ac[i]<0.78*rms || ac[i]<=ac[i-1] || ac[i]<ac[i+1])continue;
            int last=peaks.Count-1;
            if(last>=0 && i-peaks[last]<30){
                if(ac[i]>ac[peaks[last]])peaks[last]=i;
            }else peaks.Add(i);
        }
        int m=peaks.Count;
        if(m<4){Quality="主峰不足";return;}
        double period=(Trace[start+peaks[m-1]].Us-Trace[start+peaks[0]].Us)/(double)(m-1);
        if(period<300000 || period>1500000 || peaks[0]>period*0.00015 || Window-peaks[m-1]>period*0.00015){
            Quality="峰间隔异常";return;
        }
        double variance=0;
        int shaped=0;
        for(int i=1;i<m;i++){
            int a=peaks[i-1],b=peaks[i];
            double dt=Trace[start+b].Us-Trace[start+a].Us;
            double error=Math.Abs(dt/period-1);
            if(error>0.35){Quality="波形不稳";return;}
            variance+=error*error;
            int trough=a;
            for(int j=a+1;j<b;j++) if(ac[j]<ac[trough])trough=j;
            // 主峰应有足够的起伏，排除过于对称的周期光照和窄尖峰。
            double rise=(b-trough)/(double)(b-a);
            if(ac[b]-ac[trough]>1.45*rms && rise>=0.08 && (rise<0.45 || rise>0.58))shaped++;
        }
        double cv=Math.Sqrt(variance/(m-1));
        if(cv>0.18 || shaped<(m-1)*0.45){Quality="形态不稳";return;}
        foreach(int i in peaks)Trace[start+i].Peak=true;
        Bpm=60000000/period;
        Quality=cv<0.10 && rms>70 ? "良好" : "可用";
    }
}
