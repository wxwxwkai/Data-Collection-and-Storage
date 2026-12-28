#include "datasource/esp32_source.h"
#include <QDateTime>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QThread>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace pulselab::datasource {
namespace {
QByteArray checksum(const QByteArray &body)
{
    quint16 crc = 0xffff;
    for (unsigned char c : body) {
        crc ^= quint16(c) << 8;
        for (int i=0;i<8;++i) crc = (crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0);
    }
    return QByteArray::number(crc,16).rightJustified(4,'0').toUpper();
}
qint64 number(const QByteArray &v)
{
    bool ok=false;
    auto n=v.toLongLong(&ok);
    return ok && n>=0 && QByteArray::number(n)==v ? n : -1;
}
}

QByteArray Esp32Source::encode(const QByteArray &body)
{
    return "@" + body + "*" + checksum(body) + "\n";
}
QList<QByteArray> Esp32Source::decode(QByteArray line)
{
    const auto at=line.lastIndexOf('@');
    if(at<0 || !line.endsWith('\n')) return {};
    line.remove(0,at);
    if(line.size()>128 || line.size()<10 || line.at(line.size()-6)!='*') return {};
    auto body=line.mid(1,line.size()-7);
    if(checksum(body)!=line.mid(line.size()-5,4)) return {};
    auto fields=body.split(',');
    if(fields.size()<3 || fields[1]!="1") return {};
    return fields;
}
Esp32Source::Esp32Source(QString port,int hz) : m_port(port), rate(hz)
{
    id=QRandomGenerator::global()->bounded(1,1000000000);
    poll.setTimerType(Qt::PreciseTimer);
    poll.setInterval(25);
    connect(&poll,&QTimer::timeout,this,&Esp32Source::pump);
}
Esp32Source::~Esp32Source()
{
    stop();
#ifdef Q_OS_WIN
    if(handle) CloseHandle(handle);
#endif
}
bool Esp32Source::open(QString expected,QString *why)
{
    auto reject=[&](QString msg){*why=msg;return false;};
    if((rate!=50 && rate!=100) || !QRegularExpression("^COM[1-9][0-9]{0,3}$").match(m_port).hasMatch())
        return reject("请选择正确的 COM 端口，硬件只支持 50 或 100 Hz。");
#ifdef Q_OS_WIN
    const auto path=(QStringLiteral("\\\\.\\")+m_port).toStdWString();
    handle=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
    if(handle==INVALID_HANDLE_VALUE){
        handle=nullptr;
        return reject(m_port+" 无法打开，请关闭波形工具并检查 USB 或蓝牙连接。");
    }
    DCB d{};
    d.DCBlength=sizeof(d);
    if(!GetCommState(handle,&d))return reject("读取串口参数失败");
    d.BaudRate=115200;d.ByteSize=8;d.Parity=NOPARITY;d.StopBits=ONESTOPBIT;
    d.fBinary=TRUE;d.fParity=d.fOutxCtsFlow=d.fOutxDsrFlow=d.fOutX=d.fInX=FALSE;
    d.fDtrControl=DTR_CONTROL_DISABLE;d.fRtsControl=RTS_CONTROL_DISABLE;
    d.fAbortOnError=d.fDsrSensitivity=d.fNull=FALSE;
    COMMTIMEOUTS timeouts{MAXDWORD,0,0,0,800};
    if(!SetCommState(handle,&d)||!SetCommTimeouts(handle,&timeouts))return reject("串口配置失败");
    QThread::msleep(1050);
    PurgeComm(handle,PURGE_RXCLEAR);
    QList<QByteArray> f;
    if(!transfer("HELLO",f))return reject(error);
    if(f.size()!=9 || f[0]!="I" || f[3]!=expected.toLatin1() ||
       !QRegularExpression("^[0-9A-F]{8}$").match(QString::fromLatin1(f[4])).hasMatch() ||
       !QRegularExpression("^[0-9]+[.][0-9]+[.][0-9]+$").match(QString::fromLatin1(f[5])).hasMatch()
       || f[5]=="0.0.0" || number(f[8])<0) return reject("设备身份或协议不匹配，已拒绝采集。");
    if(f[7]!="0") return reject("设备已有采集任务，请从原程序停止后再试。");
    m_boot=f[4];firmware=QString::fromLatin1(f[5]);
    if(!transfer("RATE,"+QByteArray::number(rate),f))return reject(error);
    return true;
#else
    return reject("当前实板串口适配器仅支持 Windows");
#endif
}
bool Esp32Source::readAvailable()
{
#ifdef Q_OS_WIN
    char bytes[4096]; DWORD n=0;
    if(ReadFile(handle,bytes,sizeof(bytes),&n,nullptr)){
        buffer.append(bytes,n);
        if(buffer.size()<32768)return true;
    }
#endif
    error="串口读取失败或积压过多，检查设备后重新连接。";
    return false;
}
bool Esp32Source::transfer(const QByteArray &command,QList<QByteArray> &reply)
{
#ifdef Q_OS_WIN
    const QByteArray key=QByteArray::number(++id);
    const auto wire=encode("C,1,"+key+","+command);
    for(int attempt=0;attempt<2;++attempt){
        DWORD written=0;
        if(!WriteFile(handle,wire.constData(),DWORD(wire.size()),&written,nullptr)||written!=DWORD(wire.size()))break;
        QElapsedTimer wait;
        wait.start();
        while(wait.elapsed()<1000){
            if(!readAvailable())return false;
            while(buffer.contains('\n')){
                const auto n=buffer.indexOf('\n')+1;
                reply=decode(buffer.left(n));buffer.remove(0,n);
                if(reply.size()<4 || reply[2]!=key)continue;
                if(reply[0]=="N"){error="设备拒绝命令："+QString::fromLatin1(reply[3]);return false;}
                if(command=="HELLO" && reply[0]=="I")return true;
                if(reply.size()==7 && reply[0]=="A" && reply[3]==command.split(',').first()
                   && number(reply[4])==rate && reply[5]==(command=="START"?"1":"0")
                   && number(reply[6])>=0 && number(reply[6])<=0xffffffffLL)return true;
            }
            QThread::msleep(4);
        }
    }
#endif
    error=QString::fromLatin1(command)+" 未收到正确应答，请检查端口或重新开启蓝牙。";
    return false;
}
void Esp32Source::fail(QString reason)
{
    error=reason;poll.stop();m_state=SourceState::Error;
    emit sourceError(reason);
    emit stateChanged(m_state,reason);
}
bool Esp32Source::start()
{
    QList<QByteArray> f;
    ownsStream=true;
    if(!transfer("START",f)){fail(error);return false;}
    next=number(f[6]);lastUs=-1;silence.start();
    m_state=SourceState::Running;poll.start();
    emit stateChanged(m_state,QString());
    return true;
}
bool Esp32Source::halt()
{
    poll.stop();
    if(!ownsStream)return true;
    ownsStream=false;
    QList<QByteArray> f;
    if(!transfer("STOP",f)){fail("停止未确认，请检查设备或复位。");return false;}
    return true;
}
void Esp32Source::stop()
{
    if(!halt())return;
    m_state=SourceState::Stopped;
}
void Esp32Source::pause()
{
    if(!halt())return;
    m_state=SourceState::Paused;
    emit stateChanged(m_state,"实板已停止采样，继续后重新预热。");
}
void Esp32Source::resume(){start();}

void Esp32Source::pump()
{
    if(!readAvailable()){fail(error);return;}
    DataBatch batch;
    batch.origin=origin();batch.inputMode=inputMode();batch.synthetic=false;
    batch.samplingRateHz=rate;batch.sourceLabel=sourceLabel();
    auto flush=[&]{
        if(!batch.samples.isEmpty())emit batchGenerated(batch);
        batch.samples.clear();batch.gaps.clear();
    };
    while(buffer.contains('\n')){
        const auto n=buffer.indexOf('\n')+1;
        auto f=decode(buffer.left(n));buffer.remove(0,n);
        if(f.size()<3 || (f[0]!="D" && f[0]!="S"))continue;
        if(f[2]!=m_boot){ownsStream=false;fail("设备已复位，请重新连接。");return;}
        if(f[0]=="S"){
            if(f.size()!=8 || number(f[4])!=rate || f[5]!="1" || f[7]!="0"){
                flush();fail("设备报告异常或配置变化，已结束本段。");return;
            }
            continue;
        }
        if(f.size()!=7)continue;
        const qint64 seq=number(f[3]),us=number(f[4]),raw=number(f[5]);
        if(seq<0||seq>0xffffffffLL||us<=lastUs||raw<0||raw>4095||number(f[6])!=(raw==0?1:raw==4095?2:0))continue;
        if(lastUs<0) anchor=QDateTime::currentMSecsSinceEpoch()-us/1000;
        const auto ms=anchor+us/1000;
        if(seq<next)continue;
        if(seq>next){
            flush();
            batch.gaps.append(SourceGap{next,seq-1,ms-(seq-next)*1000/rate,ms});
        }
        const bool good=lastUs<0 || (seq==next && qAbs((us-lastUs)*rate-1000000)<=200000);
        batch.samples.append(SourceSample{seq,ms,raw,QStringLiteral("ADC_FLAG_")+QString::fromLatin1(f[6]),us,good});
        lastUs=us;next=seq+1;silence.restart();
    }
    flush();
    if(silence.elapsed()>=3000)fail("连续 3 秒没有有效样本，已终止采集。");
}
}
