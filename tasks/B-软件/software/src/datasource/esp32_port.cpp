#include "datasource/esp32_source.h"
#include <QThread>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace pulselab::datasource {
// 只在此文件访问物理端口；离屏回归在独立测试程序中链接内存串口。
void Esp32Source::closePort()
{
#ifdef Q_OS_WIN
    if(handle) CloseHandle(handle);
#endif
    handle=nullptr;
}

bool Esp32Source::openPort(QString *why)
{
    auto reject=[&](QString msg){*why=msg;return false;};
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

bool Esp32Source::sendWire(const QByteArray &wire)
{
#ifdef Q_OS_WIN
    DWORD written=0;
    return WriteFile(handle,wire.constData(),DWORD(wire.size()),&written,nullptr) && written==DWORD(wire.size());
#else
    return false;
#endif
}
}
