using System;
using System.IO.Ports;
using System.Diagnostics;
using System.Text.RegularExpressions;

class PulseStatus {
    static readonly string[] faults = { "无故障报告", "ADC 读取失败", "超期或丢样", "ADC 失败且超期或丢样" };

    internal static string Describe(string line) {
        string body = PulseView.Body(line);
        if (!Regex.IsMatch(body, @"^S,1,[0-9A-F]{8},[0-9]+,(50|100),[01],[0-9]+,[0-3]$")) return null;
        string[] f = body.Split(',');
        return String.Format("{0}  {1} Hz  下一序号 {2}  {3}  启动号 {4}",
            f[5]=="1" ? "采集中" : "已停止", f[4], f[6], faults[int.Parse(f[7])], f[2]);
    }

    static int Main(string[] args) {
        string name = args.Length==0 ? "COM5" : args[0];
        Console.WriteLine("{0}  只监听状态，不发送命令。按 Q 退出。", name);
        try {
            using (SerialPort port = new SerialPort(name,115200) { ReadTimeout=300 }) {
                port.Open();
                Stopwatch age = Stopwatch.StartNew();
                while (!Console.KeyAvailable || Console.ReadKey(true).Key != ConsoleKey.Q) {
                    string status = null;
                    try { status = Describe(port.ReadLine()); }
                    catch (TimeoutException) {}
                    if (status != null) {
                        Console.WriteLine("{0:HH:mm:ss}  {1}", DateTime.Now, status);
                        age.Restart();
                    } else if (age.ElapsedMilliseconds > 3000) {
                        Console.WriteLine("未收到有效状态，请检查端口、连接或绘图模式。");
                        age.Restart();
                    }
                }
            }
            return 0;
        } catch (Exception ex) {
            Console.WriteLine("无法读取 {0}，请检查端口是否被占用。{1}", name, ex.Message);
            return 1;
        }
    }
}
