using System;

class PulseAnalysisTest {
    static void Check(bool pass,string label){
        Console.WriteLine(label+" "+pass);
        if(!pass)Environment.ExitCode=1;
    }
    static void Main(){
        foreach(int bpm in new[]{60,75,102,120,150}){
            PulseAnalysis s=new PulseAnalysis();
            int ok=0,invalid=0;
            for(uint i=0;i<2250;i++){
                double t=i*bpm/6000.0;
                double f=t-Math.Floor(t);
                int raw=(int)(1700+850*Math.Exp(-Math.Pow((f-0.23)/0.13,2))+180*Math.Exp(-Math.Pow((f-0.68)/0.12,2))+10*Math.Sin(i*2));
                if(i>=900 && i<1050)raw=1900+(int)(20*Math.Sin(i));
                s.Add(i,i*10000L,raw);
                if(i<599 && s.Bpm.HasValue)invalid++;
                if(i>=990 && i<1550 && s.Bpm.HasValue)invalid++;
                if(i>=1700 && s.Bpm.HasValue && Math.Abs(s.Bpm.Value-bpm)<2)ok++;
            }
            Check(ok>510 && invalid==0,"目标 "+bpm+"，恢复后正确 "+ok+"/550，误报 "+invalid+"，"+s.Quality);
            s.Add(2251,22510000,1750);
            Check(!s.Bpm.HasValue && s.Count==1,"缺口");
            s.Add(2252,22520000,0);
            Check(!s.Bpm.HasValue && s.Count==0,"削顶");
        }
        for(int mode=0;mode<5;mode++){
            PulseAnalysis s=new PulseAnalysis();
            int count=0;
            for(uint i=0;i<1500;i++){
                int x=mode==0?1900:mode==1?4095:mode==2?0:mode==3?(int)(1900+300*Math.Sin(i*2*Math.PI/100)):1900+(int)(i%100<50?220:-220);
                s.Add(i,i*10000L,x);
                if(s.Bpm.HasValue)count++;
            }
            Check(count==0,"干扰 "+mode+" 误报 "+count);
        }
    }
}
