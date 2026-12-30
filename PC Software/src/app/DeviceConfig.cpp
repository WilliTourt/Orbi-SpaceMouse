#include <QApplication>
#include <QTime>
#include <QRegularExpression>
#include <QVersionNumber>
#include <atomic>
#include <array>
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include "HoverButton.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Storage.Streams.h>
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QDialog>
#include <QTabWidget>
#include <QLineEdit>
#include "AnimatedCheckBox.h"
#include "ConfigComboBox.h"
#include "SegmentedChoice.h"
#include "ColorEditor.h"
#include "StudioDialog.h"
#include <QStyle>

namespace {
void setDeviceStatus(QLabel* badge, const QString& text, const char* state)
{
    badge->setToolTip(text);
    badge->setAccessibleName(text);
    badge->setProperty("deviceStatus", state);
    badge->style()->unpolish(badge);
    badge->style()->polish(badge);
    badge->update();
}
}

#include <QScrollArea>
#include <QTimer>
#include <bit>
#include <QFormLayout>
#include "SectionHeading.h"
#include <QLabel>
#include <QProgressBar>
#include <QPlainTextEdit>
#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include "ConfigSpinBox.h"
#include <QPushButton>
#include <QtEndian>
#include <condition_variable>
#include <thread>
#include "DeviceConfig.h"
#include "device/HidDevice.h"
#include <windows.h>
#include <hidsdi.h>
#include <QSettings>
#include <QElapsedTimer>
#include <QtMath>

namespace {
using namespace winrt::Windows::Devices::Bluetooth;
using namespace GenericAttributeProfile;
using namespace winrt::Windows::Devices::Enumeration;
using namespace winrt::Windows::Storage::Streams;
using namespace std::chrono_literals;

winrt::guid uuid(unsigned char id) {
    return {0x4f524249,0x4346,0x4701,{0x80,0,0,0,0,0,0,id}};
}
QByteArray bytes(const IBuffer& buf) {
    return QByteArray(reinterpret_cast<const char*>(buf.data()),buf.Length());
}
void require(bool ok, const QString& message) { if (!ok) throw message; }
void check(GattCommunicationStatus status) {
    require(status==GattCommunicationStatus::Success,QString("GATT 通信失败（%1）").arg(int(status)));
}
template<typename Operation>
auto gattResult(const Operation& operation){
    if(operation.wait_for(5s)==winrt::Windows::Foundation::AsyncStatus::Started){
        operation.Cancel();
        throw QString("蓝牙操作超时，请重试");
    }
    return operation.GetResults();
}
void write(const GattCharacteristic& c,const QByteArray& packet) {
    DataWriter writer;
    auto* start=reinterpret_cast<const uint8_t*>(packet.constData());
    writer.WriteBytes({start,start+packet.size()});
    check(gattResult(c.WriteValueAsync(writer.DetachBuffer(),GattWriteOption::WriteWithResponse)));
}
quint16 crc(const QByteArray& data) {
    quint16 value=0xffff;
    for(char byte:data.first(118)){
        value ^= quint16(quint8(byte))<<8;
        for(int i=0;i<8;++i) value=(value&0x8000)?(value<<1)^0x1021:value<<1;
    }
    return value;
}
struct Inbox {
    std::mutex lock;
    std::condition_variable changed;
    QByteArray blob;
    int expected=1, result=-1;
    bool acceptLegacySaveAck=false;
    bool invalid=false;
    void receive(bool config,const QByteArray& data){
        std::lock_guard guard(lock);
        if(config){
            if(expected!=1) return;
            if(data.size()<3 || qFromLittleEndian<quint16>(data.data())!=blob.size() ||
                blob.size()+data.size()-2>120) invalid=true;
            else blob+=data.mid(2);
        } else if (data.size()==2 &&
                   (quint8(data[0])==expected || (acceptLegacySaveAck && data[0]==0))) {
            result=quint8(data[1]);
        }
        changed.notify_all();
    }
    void begin(int cmd, bool legacySaveAck=false){
        std::lock_guard guard(lock);
        acceptLegacySaveAck=legacySaveAck;
        expected=cmd; result=-1; invalid=false; blob.clear();
    }
    QByteArray wait(){
        std::unique_lock guard(lock);
        require(changed.wait_for(guard,6s,[&]{return invalid || result>0 ||
            (result==0 && (expected!=1 || blob.size()==120));}),"设备应答超时，请读取设备配置");
        require(!invalid,"配置分片顺序或长度错误");
        require(result==0,QString("设备拒绝操作，结果码 %1").arg(result));
        if(expected==1){
            require(blob.startsWith("ORBI") && qFromLittleEndian<quint16>(blob.data()+4)==1 &&
                qFromLittleEndian<quint16>(blob.data()+6)==108,"不支持的配置协议或长度");
            require(crc(blob)==qFromLittleEndian<quint16>(blob.data()+118),"配置 CRC 校验失败");
        }
        return blob;
    }
};
struct Result { QString error,id; QByteArray config,status; };
constexpr int enterDownloadOpcode = 0x08;
constexpr int legacyStatusSize = 16;
constexpr int batteryStatusEnd = 22;

bool validStatusSize(qsizetype size)
{
    return size == legacyStatusSize || size >= batteryStatusEnd;
}
struct DeviceDisValues {
    QString serial;
    QString hardwareRevision;
};

QString readDisString(const GattDeviceService& service, const winrt::guid& uuid)
{
    try {
        auto fields = gattResult(service.GetCharacteristicsForUuidAsync(uuid));
        if (fields.Status() != GattCommunicationStatus::Success || !fields.Characteristics().Size())
            return {};
        auto value = gattResult(fields.Characteristics().GetAt(0).ReadValueAsync(BluetoothCacheMode::Uncached));
        if (value.Status() == GattCommunicationStatus::Success)
            return QString::fromUtf8(bytes(value.Value())).trimmed();
    } catch (const winrt::hresult_error&) {} catch (const QString&) {}
    return {};
}

DeviceDisValues readDeviceInformation(QString id){
    try {
        if (id.startsWith("usb:")) {
            for (const auto& device : orbi::core::enumerateHidDevices()) {
                if (device.isOrbiUsb() && QString::fromStdString(device.path) == id.mid(4))
                    return {QString::fromStdString(device.serial), {}};
            }
            return {};
        }
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment(){winrt::uninit_apartment();} } apartment;
        auto service=gattResult(GattDeviceService::FromIdAsync(id.toStdWString()));
        if(!service)return {};
        auto dev=gattResult(BluetoothLEDevice::FromIdAsync(service.Session().DeviceId().Id()));
        if(!dev)return {};
        auto info=gattResult(dev.GetGattServicesForUuidAsync(GattServiceUuids::DeviceInformation()));
        if(info.Status()!=GattCommunicationStatus::Success || !info.Services().Size())return {};
        auto dis = info.Services().GetAt(0);
        QString serial = readDisString(dis, GattCharacteristicUuids::SerialNumberString());
        if (serial.size() != 16 || !serial.startsWith("ORBI") ||
            !serial.mid(4).contains(QRegularExpression("^[0-9A-Fa-f]{12}$")))
            serial.clear();
        return {serial, readDisString(dis, GattCharacteristicUuids::HardwareRevisionString())};
    } catch(const winrt::hresult_error&) {} catch(const QString&) {}
    return {};
}
using Edits = QMap<int,QByteArray>;

QByteArray usbRequest(HANDLE handle, const QByteArray& payload, quint8 expected)
{
    QByteArray report(64, '\0');
    report[0] = 2;
    report.replace(1, payload.size(), payload);
    require(HidD_SetFeature(handle, report.data(), 64), "USB 配置请求发送失败");
    report.fill('\0');
    report[0] = 2;
    require(HidD_GetFeature(handle, report.data(), 64), "USB 配置应答读取失败");
    require(report[0] == 2, "USB 配置应答报告编号错误");
    if (quint8(report[1]) == 0x8f)
        throw QString("设备拒绝 USB 请求，原因码 %1").arg(quint8(report[2]));
    require(quint8(report[1]) == expected, "USB 配置应答类型错误");
    return report.mid(2);
}

winrt::handle openUsbConfig(const QString& id)
{
    const auto path = id.mid(4).toStdWString();
    const HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    require(handle != INVALID_HANDLE_VALUE, "无法打开 USB 配置接口");
    winrt::handle device(handle);
    PHIDP_PREPARSED_DATA data = nullptr;
    require(HidD_GetPreparsedData(device.get(), &data), "无法读取 USB HID 描述符");
    HIDP_CAPS caps{};
    const auto status = HidP_GetCaps(data, &caps);
    HidD_FreePreparsedData(data);
    require(status == HIDP_STATUS_SUCCESS && caps.FeatureReportByteLength == 64,
            "当前 USB 固件未提供配置报告");
    return device;
}

std::mutex usbTransaction;

QByteArray usbStatus(HANDLE handle)
{
    return usbRequest(handle, QByteArray(1, 4), 0x83).left(32);
}

void checkUsbAck(HANDLE handle, const QByteArray& request, quint8 opcode)
{
    const auto ack = usbRequest(handle, request, 0x82);
    require(quint8(ack[0]) == opcode, "USB 命令应答编号错误");
    require(ack[1] == 0, QString("设备拒绝操作，结果码 %1").arg(quint8(ack[1])));
}

void exchangeUsb(Result& result, const Edits& edits, const QByteArray& command)
{
    const std::lock_guard lock(usbTransaction);
    const auto handle = openUsbConfig(result.id);
    if (!command.isEmpty()) {
        const quint8 opcode = quint8(command[0]);
        checkUsbAck(handle.get(), QByteArray(1, 3) + command, opcode);
        if (opcode == 7 || opcode == enterDownloadOpcode)
            return;
        if (opcode == 4) {
            std::this_thread::sleep_for(1500ms);
            const auto deadline = std::chrono::steady_clock::now() + 60s;
            for (;;) {
                const auto status = usbStatus(handle.get());
                const auto state = quint8(status[3]);
                require(state != 6, "设备标定失败，请保持摇杆静止后重试");
                if ((state == 4 || state == 5) && (quint8(status[6]) & 8))
                    break;
                require(std::chrono::steady_clock::now() < deadline, "等待标定完成超时");
                std::this_thread::sleep_for(1s);
            }
        }
    }
    const auto read = [&] {
        QByteArray blob;
        for (quint16 offset : {0, 60}) {
            QByteArray request(3, 0);
            request[0] = 1;
            qToLittleEndian(offset, request.data() + 1);
            const auto reply = usbRequest(handle.get(), request, 0x81);
            require(qFromLittleEndian<quint16>(reply.constData()) == offset, "USB 配置分片偏移错误");
            blob += reply.mid(2, 60);
        }
        require(blob.startsWith("ORBI") && qFromLittleEndian<quint16>(blob.constData() + 4) == 1 &&
                qFromLittleEndian<quint16>(blob.constData() + 6) == 108, "不支持的配置协议或长度");
        require(crc(blob) == qFromLittleEndian<quint16>(blob.constData() + 118), "配置 CRC 校验失败");
        return blob;
    };
    result.config = read();
    if (!edits.isEmpty()) {
        auto updated = result.config;
        for (auto it = edits.cbegin(); it != edits.cend(); ++it)
            updated.replace(10 + it.key(), it.value().size(), it.value());
        qToLittleEndian<quint16>(crc(updated), updated.data() + 118);
        for (quint16 offset : {0, 60}) {
            QByteArray request(3, 0);
            request[0] = 2;
            qToLittleEndian(offset, request.data() + 1);
            checkUsbAck(handle.get(), request + updated.mid(offset, 60), 2);
        }
        result.config = read();
        require(result.config == updated, "设备读回配置与写入内容不一致");
    }
    result.status = usbStatus(handle.get());
}

Result exchange(QString previousId, Edits edits, QByteArray command){
    static std::mutex transaction;
    std::lock_guard serialize(transaction);
    Result r;
    try {
        if (previousId.startsWith("usb:")) {
            r.id = previousId;
            exchangeUsb(r, edits, command);
            return r;
        }
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment(){winrt::uninit_apartment();} } apartment;
        auto devices=gattResult(DeviceInformation::FindAllAsync(GattDeviceService::GetDeviceSelectorFromUuid(uuid(1))));
        require(devices.Size()<=1,"发现多个 Orbi 配置服务，请只连接目标设备");
        GattDeviceService service{nullptr};
        if(devices.Size()){
            service=gattResult(GattDeviceService::FromIdAsync(devices.GetAt(0).Id()));
        }
        if(!service){
            auto paired=gattResult(DeviceInformation::FindAllAsync(
                BluetoothLEDevice::GetDeviceSelectorFromPairingState(true)));
            for(auto info:paired){
                auto peripheral=gattResult(BluetoothLEDevice::FromIdAsync(info.Id()));
                if(!peripheral || peripheral.ConnectionStatus()!=BluetoothConnectionStatus::Connected) continue;
                auto found=gattResult(peripheral.GetGattServicesForUuidAsync(uuid(1),BluetoothCacheMode::Uncached));
                if(found.Status()!=GattCommunicationStatus::Success || !found.Services().Size()) continue;
                require(!service,"发现多个已连接的 Orbi，请只连接目标设备");
                service=found.Services().GetAt(0);
            }
        }
        require(bool(service),"未发现 Orbi，请确认设备已连接并运行");
        r.id=QString::fromWCharArray(service.DeviceId().c_str());
        require(previousId.isEmpty() || previousId==r.id,"设备已更换，请重新读取设备配置");
        auto chars=gattResult(service.GetCharacteristicsAsync(BluetoothCacheMode::Uncached));
        check(chars.Status());
        auto characteristic=[&](int n){
            for(auto c:chars.Characteristics()) if(c.Uuid()==uuid(n)) return c;
            throw QString("配置服务缺少特征 %1").arg(n);
        };
        auto cfg=characteristic(2), upload=characteristic(3), cmd=characteristic(4);
        auto resp=characteristic(5), status=characteristic(6);
        auto inbox=std::make_shared<Inbox>();
        auto cfgToken=cfg.ValueChanged(winrt::auto_revoke,[inbox](auto&&,auto&& args){
            inbox->receive(true,bytes(args.CharacteristicValue()));
        });
        auto respToken=resp.ValueChanged(winrt::auto_revoke,[inbox](auto&&,auto&& args){
            inbox->receive(false,bytes(args.CharacteristicValue()));
        });
        for(auto c:{cfg,resp})
            check(gattResult(c.WriteClientCharacteristicConfigurationDescriptorAsync(
                GattClientCharacteristicConfigurationDescriptorValue::Notify)));
        auto readStatusSnapshot=[&]{
            auto snapshot=gattResult(status.ReadValueAsync(BluetoothCacheMode::Uncached));
            check(snapshot.Status());
            r.status=bytes(snapshot.Value());
            require(validStatusSize(r.status.size()),"设备状态长度错误");
        };
        readStatusSnapshot();
        auto read=[&]{
            inbox->begin(1);
            write(cmd,QByteArray(1,1));
            return inbox->wait();
        };
        if(!command.isEmpty()){
            const int opcode=quint8(command[0]);
            inbox->begin(opcode);
            write(cmd,command);
            inbox->wait();
            if(opcode==5 || opcode==6 || opcode==7 || opcode==enterDownloadOpcode) return r;
            if(opcode==4){
                // The command ACK starts calibration. The firmware publishes
                // status once per second and saves coefficients before returning
                // to Running or Idle. Skip the previous published status.
                std::this_thread::sleep_for(1500ms);
                const auto deadline=std::chrono::steady_clock::now()+60s;
                for(;;){
                    readStatusSnapshot();
                    const int state=quint8(r.status[3]);
                    require(state!=6,"设备标定失败，请保持摇杆静止后重试");
                    if((state==4 || state==5) && (quint8(r.status[6])&0x08))break;
                    require(std::chrono::steady_clock::now()<deadline,"等待标定完成超时，请读取设备配置确认结果");
                    std::this_thread::sleep_for(1s);
                }
            }
        }
        r.config=read();
        if(!edits.isEmpty()){
            auto updated=r.config;
            for(auto it=edits.cbegin();it!=edits.cend();++it)
                updated.replace(10+it.key(),it.value().size(),it.value());
            qToLittleEndian<quint16>(crc(updated),updated.data()+118);
            // Current firmware acknowledges CFG_WRITE as Save (0x03).
            inbox->begin(3, true);
            for(int offset=0;offset<updated.size();offset+=18){
                QByteArray packet(2,0);
                qToLittleEndian<quint16>(offset,packet.data());
                write(upload,packet+updated.mid(offset,18));
            }
            inbox->wait();
            r.config=read();
            require(r.config==updated,"设备读回配置与写入内容不一致");
        }
    } catch(const QString& err){r.error=err;}
      catch(const winrt::hresult_error& err){r.error=QString::fromWCharArray(err.message().c_str());}
      catch(const std::exception& err){r.error=QString::fromUtf8(err.what());}
    return r;
}
}
namespace {
QByteArray integerBytes(quint32 v,int size){
    char raw[4];
    qToLittleEndian(v,raw);
    return QByteArray(raw,size);
}
quint32 number(const QByteArray& b){
    QByteArray padded=b.leftJustified(4,0);
    return qFromLittleEndian<quint32>(padded.constData());
}
float real(const QByteArray& b){return std::bit_cast<float>(number(b));}

struct Field {
    int offset,size;
    std::function<void(QByteArray)> show;
    std::function<QByteArray()> value;
    QByteArray displayed;
};
}
std::pair<int, bool> usbBatteryReading(const QByteArray& status)
{
    const bool charging = status.size() > 6 && (quint8(status[6]) & 0x02);
    // Older firmware reserved byte 22 and could return zero.
    if (status.size() <= 22 ||
        std::array{quint8(status[0]), quint8(status[1]), quint8(status[2])} <
        std::array<quint8, 3>{1, 1, 5})
        return {-1, charging};
    const int percent = quint8(status[22]);
    return {percent <= 100 ? percent : -1, charging};
}

void readDeviceBattery(QWidget* context,const QString& deviceId,std::function<void(int,bool)> received){
    auto* watcher=new QFutureWatcher<std::pair<int,bool>>(context);
    QObject::connect(watcher,&QFutureWatcher<std::pair<int,bool>>::finished,context,[watcher,received]{
        auto [percent,charging]=watcher->result();
        received(percent,charging);
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([deviceId]{
        try {
            if (deviceId.startsWith("usb:")) {
                const std::lock_guard lock(usbTransaction);
                const auto device = openUsbConfig(deviceId);
                return usbBatteryReading(usbStatus(device.get()));
            }
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            struct Apartment { ~Apartment(){winrt::uninit_apartment();} } apartment;
            auto devices=DeviceInformation::FindAllAsync(
                BluetoothLEDevice::GetDeviceSelectorFromPairingState(true)).get();
            for(auto info:devices){
                auto dev=BluetoothLEDevice::FromIdAsync(info.Id()).get();
                if(!dev || dev.ConnectionStatus()!=BluetoothConnectionStatus::Connected) continue;
                auto config=dev.GetGattServicesForUuidAsync(uuid(1)).get();
                if(config.Status()!=GattCommunicationStatus::Success || !config.Services().Size())continue;
                auto battery=dev.GetGattServicesForUuidAsync(GattServiceUuids::Battery()).get();
                if(battery.Status()!=GattCommunicationStatus::Success || !battery.Services().Size())continue;
                auto level=battery.Services().GetAt(0).GetCharacteristicsForUuidAsync(GattCharacteristicUuids::BatteryLevel()).get();
                if(level.Status()!=GattCommunicationStatus::Success || !level.Characteristics().Size())continue;
                auto result=level.Characteristics().GetAt(0).ReadValueAsync(BluetoothCacheMode::Uncached).get();
                if(result.Status()==GattCommunicationStatus::Success && result.Value().Length()==1){
                    int percent=result.Value().data()[0];
                    if(percent>100)continue;
                    bool charging=false;
                    auto states=config.Services().GetAt(0).GetCharacteristicsForUuidAsync(uuid(6)).get();
                    if(states.Status()==GattCommunicationStatus::Success && states.Characteristics().Size()){
                        auto snapshot=states.Characteristics().GetAt(0).ReadValueAsync(BluetoothCacheMode::Uncached).get();
                        if(snapshot.Status()==GattCommunicationStatus::Success && validStatusSize(snapshot.Value().Length()))
                            charging=(snapshot.Value().data()[6]&2)!=0;
                    }
                    return std::pair{percent,charging};
                }
            }
        } catch(const winrt::hresult_error&) {} catch(const QString&) {}
        return std::pair{-1,false};
    }));
}

void readLightingConfig(QWidget* context, const QString& deviceId, ConfigReceived received){
    auto* watcher=new QFutureWatcher<Result>(context);
    QObject::connect(watcher,&QFutureWatcher<Result>::finished,context,[watcher,received]{
        const Result result=watcher->result();
        watcher->deleteLater();
        received(result.error.isEmpty() ? DeviceSnapshot{result.config,result.status,result.id} : DeviceSnapshot{});
    });
    watcher->setFuture(QtConcurrent::run(exchange,deviceId,Edits{},QByteArray{}));
}

namespace {
struct LinkStatus { QByteArray bytes; QString signal; uint64_t address=0; };

QString signalStrength(const GattDeviceService& service){
    try {
        const winrt::hstring key=L"System.Devices.Aep.SignalStrength";
        auto properties=winrt::single_threaded_vector<winrt::hstring>({key});
        auto info=gattResult(DeviceInformation::CreateFromIdAsync(service.Session().DeviceId().Id(),
            properties,DeviceInformationKind::AssociationEndpoint));
        if(info){
            auto value=info.Properties().TryLookup(key);
            if(value){
                const int dbm=winrt::unbox_value<int32_t>(value);
                if(dbm<0 && dbm>=-127)return QString("%1 dBm").arg(dbm);
            }
        }
    } catch(const winrt::hresult_error&) {} catch(const QString&) {}
    return {};
}

LinkStatus readStatus(QString id){
    try {
        if (id.startsWith("usb:")) {
            const std::lock_guard lock(usbTransaction);
            const auto handle = openUsbConfig(id);
            return {usbStatus(handle.get()), {}};
        }
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment(){winrt::uninit_apartment();} } apartment;
        auto service=GattDeviceService::FromIdAsync(id.toStdWString()).get();
        if(!service)return {};
        auto found=service.GetCharacteristicsForUuidAsync(uuid(6)).get();
        if(found.Status()!=GattCommunicationStatus::Success || !found.Characteristics().Size())return {};
        auto result=found.Characteristics().GetAt(0).ReadValueAsync(BluetoothCacheMode::Uncached).get();
        if(result.Status()==GattCommunicationStatus::Success){
            LinkStatus sample{bytes(result.Value()),signalStrength(service)};
            auto peer=gattResult(BluetoothLEDevice::FromIdAsync(service.Session().DeviceId().Id()));
            if(peer)sample.address=peer.BluetoothAddress();
            return sample;
        }
    } catch(const winrt::hresult_error&) {} catch(const QString&) {}
    return {};
}

class ConfigPage final : public QWidget {
    QString id;
    QByteArray pending;
    QVector<Field> fields;
    QFutureWatcher<Result> watcher;
    QProcess firmwareProcess;
    QDialog* firmwareDialog=nullptr;
    QLabel* firmwareProgressLabel=nullptr;
    QProgressBar* firmwareProgress=nullptr;
    QPlainTextEdit* firmwareLog=nullptr;
    void clearFirmwareFiles() const {
        const auto dir=QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)+"/OrbiFirmware");
        for(const auto& name:QStringList{"bootloader.bin","partition-table.bin","ota_data_initial.bin","Orbi.bin","SHA256SUMS.txt"})
            QFile::remove(dir.filePath(name));
        dir.rmdir(dir.absolutePath());
    }
    QTimer poll;
    Advertisement::BluetoothLEAdvertisementWatcher radio{nullptr};
    std::shared_ptr<std::atomic<int>> radioSample;
    uint64_t radioAddress=0;
    void stopSignalScan(){
        if(radio){try{radio.Stop();}catch(const winrt::hresult_error&){} radio=nullptr;}
        radioAddress=0;
        radioSample.reset();
    }
    void watchSignal(uint64_t address){
        if(address==radioAddress)return;
        stopSignalScan();
        if(!address)return;
        try {
            radio=Advertisement::BluetoothLEAdvertisementWatcher();
            auto latest=std::make_shared<std::atomic<int>>(0);
            radio.Received([address,latest](auto const&,auto const& packet){
                const int strength=packet.RawSignalStrengthInDBm();
                if(packet.BluetoothAddress()==address && strength<0 && strength>=-127)latest->store(strength);
            });
            radio.Start();
            radioAddress=address;
            radioSample=latest;
        } catch(const winrt::hresult_error&){stopSignalScan();}
    }
    QString informationDevice;
    int informationGeneration=0;
    std::function<void()> onEnter;
    QFutureWatcher<LinkStatus> statusWatcher;
    QByteArray currentConfig;
    int pollGeneration=0;
    bool preserveDraft=false;
    bool retryEntryRead=false;
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        if(onEnter){onEnter();poll.start(1000);}
    }
    void hideEvent(QHideEvent* event) override {
        stopSignalScan();
        poll.stop();
        QWidget::hideEvent(event);
    }
    int generation=0,requestGeneration=0;
public:
    ~ConfigPage() override {
        clearFirmwareFiles();
    }
    QList<std::function<void(bool)>> unitControls;
    std::function<void(const DeviceSnapshot&)> populate;
    void load(const DeviceSnapshot& snapshot){retryEntryRead=false;++generation;preserveDraft=false;pending.clear();populate(snapshot);}
    ConfigPage(QWidget* parent, ConfigReceived received, bool lighting) : QWidget(parent) {
    auto* layout=new QVBoxLayout(this);
    auto* message=new QLabel("正在读取设备配置…");
    if (!lighting)
        message->setObjectName("DeviceConfigFeedback");
    message->setWordWrap(true);
    layout->setContentsMargins(0,0,0,0);
    auto* tabs=new QScrollArea;
    tabs->setWidgetResizable(true);
    auto* sections=new QWidget;
    auto* column=new QVBoxLayout(sections);
    column->setSpacing(lighting?18:40);
    column->setContentsMargins(0,20,12,22);
    if(lighting)column->addWidget(message);
    tabs->setWidget(sections);
    layout->addWidget(tabs,1);
    QList<QWidget*> deviceSections;
    auto page=[&](QString title){
        auto* body=new QWidget;
        auto* sectionLayout = new QVBoxLayout(body);
        sectionLayout->setContentsMargins(0,0,0,0);
        sectionLayout->setSpacing(18);
        if (!lighting) sectionLayout->addWidget(new SectionHeading(title));
        auto* form=new QFormLayout;
        form->setContentsMargins(lighting ? 0 : SectionHeading::ruleLeft,0,0,0);
        form->setHorizontalSpacing(lighting?12:30);
        form->setVerticalSpacing(lighting?14:18);
        sectionLayout->addLayout(form);
        body->setObjectName("ConfigSection");
        column->addWidget(body);
        deviceSections.append(body);
        body->setVisible(lighting == (title == "灯光"));
        return form;
    };
    auto* about=page("关于");
    column->insertWidget(0,about->parentWidget());
    auto* firmware=new QLabel("—");
    about->addRow("固件版本",firmware);
    auto* hardwareRevision = new QLabel("—");
    hardwareRevision->setTextFormat(Qt::PlainText);
    hardwareRevision->setTextInteractionFlags(Qt::TextSelectableByMouse);
    about->addRow("硬件版本", hardwareRevision);
    auto* serial=new QLabel;
    serial->setObjectName("SerialNumber");
    serial->setTextInteractionFlags(Qt::TextSelectableByMouse);
    about->addRow("序列号",serial);
    auto* form=page("摇杆");
    const auto infoLabel=[&](const QString& label,const QString& hint){
        auto* row=new QWidget;
        auto* layout=new QHBoxLayout(row);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(3);
        layout->addWidget(new QLabel(label));
        auto* help=new QLabel;
        help->setPixmap(QIcon(":/art/question.svg").pixmap(14, 14));
        help->setFixedSize(14, 14);
        help->setAlignment(Qt::AlignCenter);
        help->setToolTip(hint);
        layout->addWidget(help, 0, Qt::AlignVCenter);
        layout->addStretch();
        return row;
    };
    const auto hintFor=[&](const QString& label)->QString{
        if(label=="位移死区")return "忽略小范围位移输入，避免设备静止时视角漂移。";
        if(label=="旋转死区")return "忽略小范围旋转输入，避免设备静止时视角漂移。";
        if(label=="位移满量程")return "设置位移达到 100% 时对应的物理距离。";
        if(label=="旋转满量程")return "设置旋转达到 100% 时对应的旋转角度。";
        if(label=="反向轴")return "反转所选轴的输入方向。";
        if(label=="加密超时")return "设备等待已配对蓝牙加密连接的最长时间。";
        return {};
    };
    auto numeric=[&](QString label,int offset,int size,int lo,int hi,QString unit,int step=1){
        auto* spin=new ConfigSpinBox<QSpinBox>;
        spin->setRange(lo,hi);spin->setSingleStep(step);spin->setSuffix(unit);
        spin->setFixedWidth(146);
        if (!lighting) {
            spin->setProperty("outlinedFormControl", true);
            spin->setFixedHeight(orbi::theme::formControlHeight);
        }
        const auto hint=hintFor(label);
        form->addRow(hint.isEmpty()?static_cast<QWidget*>(new QLabel(label)):infoLabel(label,hint),spin);
        form->setAlignment(spin,Qt::AlignRight);
        fields.append({offset,size,[spin](auto b){spin->setValue(number(b));},
            [spin,size]{return integerBytes(spin->value(),size);}});
        return spin;
    };
    auto decimal=[&](QString label,int offset,double lo,double hi,int digits,QString unit){
        auto* spin=new ConfigSpinBox<QDoubleSpinBox>;
        spin->setDecimals(digits);spin->setRange(lo,hi);spin->setSuffix(unit);
        spin->setSingleStep(std::pow(10.,1-digits));
        spin->setFixedWidth(146);
        if (!lighting) {
            spin->setProperty("outlinedFormControl", true);
            spin->setFixedHeight(orbi::theme::formControlHeight);
        }
        const auto hint=hintFor(label);
        form->addRow(hint.isEmpty()?static_cast<QWidget*>(new QLabel(label)):infoLabel(label,hint),spin);
        form->setAlignment(spin,Qt::AlignRight);
        if(unit==" rad"){
            auto render=[=](bool degrees){
                const QSignalBlocker guard(spin);
                const double factor=degrees?qRadiansToDegrees(1.):1.;
                spin->setDecimals(degrees?digits+1:digits);
                spin->setRange(lo*factor,hi*factor);
                spin->setSingleStep(std::pow(10.,1-digits)*factor);
                spin->setSuffix(degrees?"°":" rad");
                spin->setValue(spin->property("radians").toDouble()*factor);
            };
            spin->setProperty("radians",lo);
            unitControls.append(render);
            connect(spin,&QDoubleSpinBox::valueChanged,this,[spin](double v){
                spin->setProperty("radians",spin->suffix()=="°"?qDegreesToRadians(v):v);
            });
            fields.append({offset,4,[spin,render](auto b){
                spin->setProperty("radians",double(real(b)));render(spin->suffix()=="°");
            },[spin]{return integerBytes(std::bit_cast<quint32>(spin->property("radians").toFloat()),4);}});
            return;
        }
        fields.append({offset,4,[spin](auto b){spin->setValue(real(b));},
            [spin]{return integerBytes(std::bit_cast<quint32>(float(spin->value())),4);}});
    };
    auto flags=[&](QString label,int offset,QStringList names){
        auto* row=new QHBoxLayout;
        QList<QCheckBox*> boxes;
        for(const auto& name:names){
            auto* box=new AnimatedCheckBox(name);row->addWidget(box);boxes.append(box);
        }
        const auto hint=hintFor(label);
        form->addRow(hint.isEmpty()?static_cast<QWidget*>(new QLabel(label)):infoLabel(label,hint),row);
        fields.append({offset,1,[boxes](auto b){
            for(int i=0;i<boxes.size();++i)boxes[i]->setChecked(number(b)&(1<<i));
        },[boxes]{
            int mask=0;
            for(int i=0;i<boxes.size();++i)if(boxes[i]->isChecked())mask|=1<<i;
            return integerBytes(mask,1);
        }});
    };
    auto choice=[&](QString label,int offset,QStringList names,bool useDropdown){
        if(useDropdown){
            auto* combo=new ConfigComboBox;combo->addItems(names);form->addRow(label,combo);
            fields.append({offset,1,[combo](auto b){combo->setCurrentIndex(number(b));},
                [combo]{return integerBytes(combo->currentIndex(),1);}});
            return;
        }
        auto* segments=new SegmentedChoice(names);
        segments->setAccessibleName(label);
        auto* row = new QHBoxLayout;
        row->setContentsMargins(0,0,SectionHeading::ruleRight,0);
        row->addWidget(new QLabel(label));
        row->addStretch();
        row->addWidget(segments);
        form->addRow(row);
        fields.append({offset,1,[segments](auto b){segments->setCurrentIndex(number(b));},
            [segments]{return integerBytes(segments->currentIndex(),1);}});
    };
    auto color=[&](QString label,int offset){
        auto* editor=new ColorEditor(label);
        form->addRow(editor);
        unitControls.append([editor](bool degrees){editor->setDegrees(degrees);});
        fields.append({offset,4,[editor](auto raw){editor->setColor(QColor::fromRgb(number(raw)));},
            [editor]{return integerBytes(editor->color().rgb() & 0xffffff,4);}});
    };
    decimal("位移死区",0,.005,.5,4," mm");
    decimal("旋转死区",4,.0005,.05,5," rad");
    decimal("位移满量程",8,.5,5,3," mm");
    decimal("旋转满量程",12,.05,.5,4," rad");
    flags("反向轴",16,{"X","Y","Z","Rx","Ry","Rz"});
    form=page("灯光");
    flags("灯环",17,{"启用"});
    numeric("亮度",18,1,1,100," %");
    choice("摇杆灯效",32,{"常亮单色","单色呼吸","单色呼吸波","静态彩虹","旋转彩虹","单色跟随倾斜","彩虹跟随倾斜"},true);
    color("单色灯光",28);
    flags("按键闪光",33,{"启用"});flags("触发按键",34,{"左键","右键"});
    numeric("闪光时长",36,2,0,2000," ms");
    color("闪光颜色",40);
    decimal("伽马",20,1,4,2,"");
    for(int i=0;i<3;++i)numeric(QString("白平衡 · %1").arg(QStringList{"红","绿","蓝"}[i]),24+i,1,0,255,"");
    flags("板载指示灯",44,{"启用"});
    form=page("连接");
    choice("HID 传输",45,{"自动","仅 BLE","仅 USB"},false);
    auto* name=new QLineEdit;
    name->setObjectName("DeviceNameInput");
    auto* nameField=new QWidget;
    nameField->setObjectName("NameField");
    nameField->setProperty("outlinedFormControl", true);
    nameField->setFixedSize(228,orbi::theme::formControlHeight);
    auto* nameLayout=new QHBoxLayout(nameField);
    nameLayout->setContentsMargins(14,0,14,0);
    name->setFrame(false);
    nameLayout->addWidget(name);
    form->addRow(infoLabel("设备名称（重启生效）",
                           "设备名称最多16个UTF-8字节，修改后需重启。"), nameField);
    form->setAlignment(nameField,Qt::AlignRight);
    fields.append({46,16,[name](auto b){name->setText(QString::fromUtf8(b.split('\0').first()));},
        [name]{return name->text().toUtf8().leftJustified(16,0);}});
    auto* pairing=numeric("配对窗口时长",62,2,0,600," s");
    numeric("加密超时",64,2,500,30000," ms");
    form=page("电源");
    auto* charge=numeric("充电电流",66,2,300,1800," mA",100);
    auto* battery = new QGridLayout;
    battery->setHorizontalSpacing(16);
    battery->setVerticalSpacing(12);
    const QStringList batteryCaptions = {"实际充电电流", "放电电流", "电池电压"};
    QList<QLabel*> batteryValues;
    for (int i = 0; i < batteryCaptions.size(); ++i) {
        auto* caption = new QLabel(batteryCaptions[i]);
        caption->setObjectName("StatusCaption");
        auto* value = new QLabel("—");
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        battery->addWidget(caption, i / 2, 2 * (i % 2));
        battery->addWidget(value, i / 2, 2 * (i % 2) + 1);
        batteryValues.append(value);
    }
    battery->setColumnStretch(1, 1);
    battery->setColumnStretch(3, 1);
    form->addRow(battery);
    form=page("状态");
    auto* statusSection=form->parentWidget();
    column->removeWidget(statusSection);
    column->insertWidget(column->indexOf(about->parentWidget())+1,statusSection);
    auto* badges = new QGridLayout;
    badges->setContentsMargins(SectionHeading::ruleLeft, 4, SectionHeading::ruleRight, 8);
    badges->setHorizontalSpacing(0);
    badges->setVerticalSpacing(12);
    for (int column = 0; column < 4; ++column)
        badges->setColumnStretch(column, 1);
    QList<QLabel*> icons;
    const QStringList symbols={"run","charge","calib","lamp"};
    const QStringList captions={"运行","充电","标定","指示灯"};
    for(int i=0;i<symbols.size();++i){
        auto* badge=new QLabel;
        badge->setObjectName("DeviceStatusIcon");
        badge->setFixedSize(34,34);
        badge->setAlignment(Qt::AlignCenter);
        badge->setProperty("deviceStatus", "unknown");
        badge->setToolTip("等待读取");
        badge->setAccessibleName("等待读取");
        badge->setPixmap(QIcon(":/art/status-"+symbols[i]+".svg").pixmap(QSize(22,22),devicePixelRatioF()));
        auto* item = new QHBoxLayout;
        item->setContentsMargins(0, 0, 0, 0);
        item->setSpacing(10);
        item->addWidget(badge);
        item->addWidget(new QLabel(captions[i]));
        item->addStretch();
        badges->addLayout(item, 0, i);
        icons.append(badge);
    }

    form->addRow(badges);

    auto* rate=new QLabel("—");rate->setObjectName("HidReportRate");
    auto* signal=new QLabel("—");
    const QStringList metrics={"运行时间","用户灯效","传感器残差","配对窗口","磁铁剩磁"};
    auto* grid = new QGridLayout;
    grid->setContentsMargins(SectionHeading::ruleLeft, 8, SectionHeading::ruleRight, 8);
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(12);
    grid->setColumnMinimumWidth(0, 112);
    grid->setColumnMinimumWidth(2, 124);
    QList<QLabel*> values;
    for(int i=0;i<metrics.size();++i){
        int row=i/2+(i>=2?1:0);
        int col=(i%2)*2;
        auto* caption=new QLabel(metrics[i]);caption->setObjectName("StatusCaption");
        auto* value=new QLabel;value->setWordWrap(true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        grid->addWidget(caption,row,col);grid->addWidget(value,row,col+1,1,i+1<metrics.size()?1:3);
        values.append(value);
    }
    auto* rateCaption=new QLabel("HID 报告率");
    auto* signalCaption=new QLabel("蓝牙信号 (RSSI)");
    rateCaption->setObjectName("StatusCaption");
    signalCaption->setObjectName("StatusCaption");
    grid->addWidget(rateCaption,1,0);
    grid->addWidget(rate,1,1);
    grid->addWidget(signalCaption,1,2);
    grid->addWidget(signal,1,3);
    grid->setColumnStretch(1,1);grid->setColumnStretch(3,1);
    auto* zeroTitle=new QLabel("六轴零点");
    zeroTitle->setObjectName("StatusCaption");
    auto* zeroBlock = new QVBoxLayout;
    zeroBlock->setContentsMargins(0, 0, 0, 0);
    zeroBlock->setSpacing(8);
    zeroBlock->addWidget(zeroTitle);
    auto* offsets = new QGridLayout;
    offsets->setContentsMargins(0, 0, 0, 0);
    offsets->setHorizontalSpacing(14);
    offsets->setVerticalSpacing(8);
    offsets->setColumnMinimumWidth(0, 112);
    offsets->addWidget(new QLabel("位移 (mm)"),1,0);
    auto* rotationUnit=new QLabel;
    offsets->addWidget(rotationUnit,2,0);
    QList<QLabel*> zeroValues;
    for(int axis=0;axis<3;++axis){
        auto* header=new QLabel(QString(1,QChar('X'+axis)));
        header->setObjectName("StatusCaption");
        header->setAlignment(Qt::AlignRight);
        offsets->addWidget(header,0,axis+1);
        offsets->setColumnStretch(axis+1,1);
        for(int row=1;row<=2;++row){
            auto* value=new QLabel;
            value->setAlignment(Qt::AlignRight);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse);
            offsets->addWidget(value,row,axis+1);
            zeroValues.append(value);
        }
    }
    zeroBlock->addLayout(offsets);
    grid->addLayout(zeroBlock, grid->rowCount(), 0, 1, grid->columnCount());
    form->addRow(grid);
    auto* pairingNotice=new QLabel;
    pairingNotice->setWordWrap(true);
    column->insertWidget(column->indexOf(statusSection),pairingNotice);
    pairingNotice->hide();
    auto* pairingClock=new QTimer(this);
    auto pairingElapsed=std::make_shared<QElapsedTimer>();
    connect(pairingClock,&QTimer::timeout,this,[=]{
        const int remaining=pairingNotice->property("seconds").toInt()-int(pairingElapsed->elapsed()/1000);
        if(remaining<=0){pairingClock->stop();pairingNotice->hide();return;}
        pairingNotice->setText(QString("已请求配对 · 预计剩余 %1 秒。重连后以设备状态为准。").arg(remaining));
    });
    auto* statusForm=form;
    form=page("维护");
    QList<QPushButton*> commands;
    const QMap<int,QString> labels={{2,"恢复出厂配置"},{4,"重新标定"},{5,"打开配对窗口"},{6,"清除蓝牙绑定"},{7,"重启设备"},{enterDownloadOpcode,"进入下载模式"}};
    for(auto it=labels.cbegin();it!=labels.cend();++it){
        const QString label=it.value();
        auto* button=new HoverButton(label);
        button->setObjectName("Command");
        if(it.key()==5 || it.key()==6)button->setProperty("commandHoverBackground",true);
        auto* destination=label=="重新标定"?statusForm:form;
        destination->addRow(button);
        button->setProperty("opcode",it.key());
        commands.append(button);
    }
    auto* firmwareUpdate = new HoverButton("使用 USB 更新到最新固件");
    firmwareUpdate->setObjectName("Command");
    firmwareUpdate->setProperty("tooltipPlacement","left");
    form->addRow(firmwareUpdate);
    firmwareUpdate->setToolTip("从远程仓库下载最新固件 Release，校验后进入 USB 下载模式刷写");
    auto* checkFirmwareUpdate = new HoverButton("检查固件更新");
    checkFirmwareUpdate->setObjectName("Command");
    about->addRow(checkFirmwareUpdate);
    auto firmwareUpdateConfirmed=std::make_shared<bool>(false);
    connect(checkFirmwareUpdate,&QPushButton::clicked,this,[this,checkFirmwareUpdate,firmwareUpdate,firmwareUpdateConfirmed,firmware] {
        checkFirmwareUpdate->setEnabled(false);
        checkFirmwareUpdate->setText("正在检查…");
        auto* network=new QNetworkAccessManager(checkFirmwareUpdate);
        QNetworkRequest request(QUrl("https://github.com/WilliTourt/Orbi-SpaceMouse/releases.atom"));
        request.setRawHeader("User-Agent","OrbiStudio");
        request.setTransferTimeout(20000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
        auto* reply=network->get(request);
        connect(reply,&QNetworkReply::finished,this,[this,reply,network,checkFirmwareUpdate,firmwareUpdate,firmwareUpdateConfirmed,firmware] {
            const auto data=reply->readAll();
            const auto error=reply->error();
            const auto errorText=reply->errorString();
            reply->deleteLater();
            network->deleteLater();
            checkFirmwareUpdate->setEnabled(true);
            checkFirmwareUpdate->setText("检查固件更新");
            if(error!=QNetworkReply::NoError) {
                StudioDialog::warning(checkFirmwareUpdate,"检查固件更新",
                    QString("无法查询 GitHub 固件发布信息。\n%1").arg(errorText));
                return;
            }
            const QString feed=QString::fromUtf8(data);
            const auto match=QRegularExpression(QStringLiteral("/releases/tag/(fw-v[^\\\"\\s<]+)")).match(feed);
            const auto latest=match.hasMatch()?match.captured(1):QString{};
            if(latest.isEmpty()) {
                StudioDialog::information(checkFirmwareUpdate,"检查固件更新","GitHub 上没有找到可用的固件更新。");
                return;
            }
            QString latestVersion=latest;
            latestVersion.remove(QRegularExpression(QStringLiteral("^fw-v")));
            QString currentVersion=firmware->text();
            currentVersion.remove(QRegularExpression(QStringLiteral("^v")));
            const auto available=QVersionNumber::fromString(latestVersion);
            const auto current=QVersionNumber::fromString(currentVersion);
            if(available.isNull() || (!current.isNull() && QVersionNumber::compare(available,current)<=0)) {
                StudioDialog::information(checkFirmwareUpdate,"检查固件更新","设备固件已是最新版本。");
                return;
            }
            const auto choice=StudioDialog::question(checkFirmwareUpdate,"检查固件更新",
                QString("发现固件 %1，当前设备为 %2。\n更新吗？")
                    .arg(latest,currentVersion.isEmpty()?QStringLiteral("未知版本"):currentVersion),
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No);
            if(choice==QMessageBox::Yes) {
                *firmwareUpdateConfirmed=true;
                firmwareUpdate->click();
            }
        });
    });
    auto renderOffsets=[=,this](bool degrees){
        rotationUnit->setText(degrees?"旋转 (°)":"旋转 (rad)");
        if(currentConfig.isEmpty())return;
        for(int i=0;i<6;++i){
            double v=real(currentConfig.mid(94+i*4,4));
            if(i>=3 && degrees)v=qRadiansToDegrees(v);
            zeroValues[2*(i%3)+i/3]->setText(QString::number(v,'f',i<3?6:8));
        }
    };
    unitControls.append(renderOffsets);
    for(auto& update:unitControls)update(QSettings().value("view/degrees",false).toBool());
    auto* bottom=new QHBoxLayout;
    bottom->setSpacing(12);
    auto* refresh=new HoverButton("读取设备配置");
    auto* save=new HoverButton("应用到设备");
    save->setObjectName("Apply");
    refresh->setObjectName("ReadDeviceConfig");
    // The lighting page already sits inside the inspector's footer margin.
    bottom->setContentsMargins(0,6,12,lighting?0:orbi::theme::footerBottomMargin);
    refresh->setFixedHeight(orbi::theme::footerControlHeight);
    save->setFixedHeight(orbi::theme::footerControlHeight);
    if(lighting){
        bottom->addStretch();
    } else {
        message->setAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        bottom->addWidget(message,1);
        bottom->addSpacing(4);
    }
    bottom->addWidget(refresh, 0, Qt::AlignBottom);
    bottom->addWidget(save, 0, Qt::AlignBottom);
    layout->addLayout(bottom);

    std::function<void(Edits,QByteArray)> run=[=,this](Edits edits,QByteArray cmd){
        if(watcher.isRunning())return;
        requestGeneration=++generation;
        pending=cmd;
        for(auto* group:deviceSections)group->setEnabled(false);refresh->setEnabled(false);save->setEnabled(false);
        message->setText(cmd==QByteArray(1,char(4))?"正在标定，请保持摇杆静止…":!cmd.isEmpty()?"正在发送设备命令…":edits.isEmpty()?"正在读取设备配置…":"正在写入并校验…");
        watcher.setFuture(QtConcurrent::run(exchange,id,edits,cmd));
    };
    auto showStatus=[=](const DeviceSnapshot& r){
        const auto& s=r.status;
        for (int i = 0; i < batteryValues.size(); ++i) {
            batteryValues[i]->setText(s.size() >= batteryStatusEnd
                ? QStringLiteral("%1 %2").arg(qFromLittleEndian<quint16>(s.constData() + legacyStatusSize + 2 * i))
                                          .arg(i == 2 ? "mV" : "mA")
                : QStringLiteral("—"));
        }
        const QStringList states={"启动","自检","标定中","配对中","运行","待机","故障"};
        const QStringList led={"灭","待机","配对","就绪","标定","低电","充电","错误"};
        const int bits=quint8(s[6]);
        auto badge=[&](int i,const QString& text,const char* state){
            setDeviceStatus(icons[i], text, state);
        };
        const int state=quint8(s[3]),light=quint8(s[4]);
        badge(0,"设备 · "+states.value(state,"未知"),state==6?"error":state==4?"active":state<=5?"pending":"unknown");
        const bool charging = bits & 0x02;
        const bool full = bits & 0x40;
        badge(1, full ? "电池已充满" : charging ? "正在充电" : "未充电",
              full || charging ? "active" : "inactive");
        badge(2, bits & 0x08 ? "标定有效" : "尚未标定", bits & 0x08 ? "active" : "inactive");
        badge(3,"指示灯 · "+led.value(light,"未知"),light==7?"error":light==5?"warning":light>7?"unknown":light?"active":"inactive");
        const QStringList modes={"常亮单色","单色呼吸","单色呼吸波","静态彩虹","旋转彩虹","单色跟随倾斜","彩虹跟随倾斜"};
        QStringList magnets;
        for(int i=0;i<3;++i)magnets<<QString::number(real(r.config.mid(82+i*4,4)),'f',1);
        rate->setToolTip(QString("主机实际收到的 HID 报告数（每秒）\n设备报告周期 %1 ms · 蓝牙连接间隔 %2")
            .arg(quint8(s[15])).arg(s[14]?QString("%1 ms").arg(quint8(s[14])):QString("无链路")));
        const QStringList readings={QString("%1 分钟").arg(number(s.mid(8,2))),modes.value(quint8(s[5]),"未知"),
            QString::number(real(s.mid(10,4)),'f',2),(bits&16)?QString("剩余 %1 秒").arg(quint8(s[7])):QString("当前未在配对"),
            magnets.join("   /   ")+" mT"};
        for(int i=0;i<values.size();++i)values[i]->setText(readings[i]);
    };
    populate=[=,this](const DeviceSnapshot& r){
        const bool usb = r.id.startsWith("usb:");
        if(r.config.isEmpty()){
            firmware->setText("—");
            ++informationGeneration;
            informationDevice.clear();
            serial->setText("—");
            hardwareRevision->setText("—");
        } else if(!lighting && informationDevice!=r.id){
            informationDevice=r.id;
            const int ticket=++informationGeneration;
            serial->setText("读取中…");
            hardwareRevision->setText("读取中…");
            // usb has no DIS, the firmware puts the revision at the end of the status snapshot
            QString statusHardwareRevision;
            if (r.status.size() >= 32) {
                const QByteArray raw = r.status.mid(23, 9);
                const int end = raw.indexOf('\0');
                statusHardwareRevision = QString::fromLatin1(end >= 0 ? raw.left(end) : raw).trimmed();
            }
            auto* lookup = new QFutureWatcher<DeviceDisValues>(this);
            connect(lookup, &QFutureWatcher<DeviceDisValues>::finished, this,
                    [this, lookup, serial, hardwareRevision, ticket, statusHardwareRevision] {
                const auto info = lookup->result();
                lookup->deleteLater();
                if (ticket != informationGeneration)
                    return;
                serial->setText(info.serial.isEmpty() ? "未读取到" : info.serial);
                const QString hardware = info.hardwareRevision.isEmpty() ? statusHardwareRevision : info.hardwareRevision;
                hardwareRevision->setText(hardware.isEmpty() ? "未读取到" : hardware);
            });
            lookup->setFuture(QtConcurrent::run(readDeviceInformation, r.id));
        }
        refresh->setEnabled(true);
        if(r.config.isEmpty()){
            stopSignalScan();signal->setText("—");signal->setToolTip({});
            id=r.id;
            signalCaption->setText(id.startsWith("usb:") ? "连接方式" : "蓝牙信号 (RSSI)");
            save->setEnabled(false);
            for(auto* value:values)value->setText("—");
            for (auto* value : batteryValues) value->setText("—");
            for(auto* value:zeroValues)value->setText("—");
            for (auto* icon : icons)
                setDeviceStatus(icon, "等待读取", "unknown");
            for(auto* group:deviceSections)group->setEnabled(false);
            message->setText("等待同步设备配置");return;
        }
        pairingClock->stop();pairingNotice->hide();
        if(id!=r.id){stopSignalScan();signal->setText("—");signal->setToolTip({});}
        id=r.id;
        signalCaption->setText(usb ? "连接方式" : "蓝牙信号 (RSSI)");
        if (usb)
            signal->setText("USB");
        for(auto& f:fields){
            const auto draft=f.value();
            const bool edited=preserveDraft && !f.displayed.isEmpty() && draft!=f.displayed;
            f.show(r.config.mid(10+f.offset,f.size));
            f.displayed=f.value();
            if(edited)f.show(draft);
        }
        currentConfig=r.config;
        renderOffsets(QSettings().value("view/degrees",false).toBool());
        showStatus(r);
        const auto& s=r.status;
        const QString version=QString("v%1.%2.%3").arg(quint8(s[0])).arg(quint8(s[1])).arg(quint8(s[2]));
        firmware->setText(version);
        const QString feedback=pending==QByteArray(1,char(4))?"标定完成，已读取剩磁和六轴零点":pending.isEmpty()?"已同步设备配置":"设备已确认命令";
        message->setText(lighting?feedback+"　·　固件 "+version:feedback);
        for(auto* group:deviceSections)group->setEnabled(true);save->setEnabled(true);
    };
    QObject::connect(&watcher,&QFutureWatcher<Result>::finished,this,[=,this]{
        if(requestGeneration!=generation)return;
        const auto r=watcher.result();refresh->setEnabled(true);
        if(!r.error.isEmpty()){
            const bool hasConfiguration=!currentConfig.isEmpty();
            for(auto* group:deviceSections)group->setEnabled(hasConfiguration);
            save->setEnabled(hasConfiguration);
            if(!pending.isEmpty() && pending[0]==5){
                if(!id.isEmpty()){pairingClock->stop();pairingNotice->hide();}
            }
            if(retryEntryRead && pending.isEmpty() && isVisible()){
                retryEntryRead=false;
                const int ticket=generation;
                QTimer::singleShot(800,this,[=,this]{if(ticket==generation && isVisible())run({},{});});
            }
            message->setText(r.error);return;
        }
        if (r.config.isEmpty()) {
            message->setText(pending == QByteArray(1, char(enterDownloadOpcode))
                ? "设备已进入下载模式，将断开当前连接。"
                : "设备已确认命令。重新连接后可读取配置。");
            return;
        }
        retryEntryRead=false;
        const DeviceSnapshot snapshot{r.config,r.status,r.id};
        populate(snapshot);preserveDraft=false;received(snapshot);
    });
    if(!lighting){
        onEnter=[=,this]{
            if(watcher.isRunning())return;
            retryEntryRead=true;
            preserveDraft=true;
            run({},{});
        };
        connect(&poll,&QTimer::timeout,this,[this]{
            if(id.isEmpty() || watcher.isRunning() || statusWatcher.isRunning())return;
            pollGeneration=generation;
            statusWatcher.setFuture(QtConcurrent::run(readStatus,id));
        });
        connect(&statusWatcher,&QFutureWatcher<LinkStatus>::finished,this,[=,this]{
            if(!isVisible() || generation!=pollGeneration || currentConfig.isEmpty())return;
            const auto sample=statusWatcher.result();
            if(sample.address)watchSignal(sample.address);
            const int live=radioSample?radioSample->exchange(0):0;
            if(live){
                signal->setText(QString("%1 dBm").arg(live));
                signal->setToolTip("最近一次蓝牙广播 · "+QTime::currentTime().toString("HH:mm:ss"));
            } else if(!sample.signal.isEmpty() && !signal->toolTip().startsWith("最近一次蓝牙广播")){
                signal->setText(sample.signal);
                signal->setToolTip("Windows 最近报告的信号强度，可能为缓存值");
            }
            const auto& status=sample.bytes;
            if(validStatusSize(status.size())){
                showStatus({currentConfig,status,id});
                if(quint8(status[6])&16){pairingClock->stop();pairingNotice->hide();}
            }
        });
    }
    auto dirty=[this]{return std::any_of(fields.begin(),fields.end(),[](const Field& f){return f.value()!=f.displayed;});};
    QObject::connect(refresh,&QPushButton::clicked,this,[=,this]{
        if(save->isEnabled() && dirty() && StudioDialog::question(this,"读取设备配置","放弃尚未写入的修改？",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        retryEntryRead=false;preserveDraft=false;if (!id.startsWith("usb:")) id.clear();run({},{});
    });
    QObject::connect(save,&QPushButton::clicked,this,[=,this]{
        if(!lighting && name->text().toUtf8().size()>16){message->setText("设备名称最多为 16 个 UTF-8 字节。");return;}
        if(!lighting && charge->value()%100!=0){message->setText("充电电流必须是 100 mA 的整数倍。");return;}
        Edits edits;
        for(const auto& f:fields)if(f.value()!=f.displayed)edits.insert(f.offset,f.value());
        if(edits.isEmpty()){message->setText("没有待写入的修改。");return;}
        run(edits,{});
    });
    for(int i=0;i<commands.size();++i)QObject::connect(commands[i],&QPushButton::clicked,this,[=,this]{
        if(dirty()){message->setText("请先写入修改，或读取设备配置以放弃修改。");return;}
        const int opcode=commands[i]->property("opcode").toInt();
        if(opcode==2 || opcode==6 || opcode==7 || opcode==enterDownloadOpcode){
            const QString prompt = opcode == enterDownloadOpcode
                ? QStringLiteral("设备将重启进入 USB 下载模式，并断开当前连接。确认继续？")
                : QStringLiteral("确认%1？").arg(labels.value(opcode));
            if(StudioDialog::question(this,labels.value(opcode),prompt,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        }
        QByteArray cmd(1,char(opcode));
        if(opcode==5){
            cmd+=integerBytes(pairing->value(),2);
            pairingNotice->setProperty("seconds",pairing->value()?pairing->value():60);
            pairingElapsed->start();
            pairingNotice->setText("正在请求打开配对窗口…");
            pairingNotice->show();pairingClock->start(1000);
        }
        run({},cmd);
    });
    QObject::connect(firmwareUpdate,&QPushButton::clicked,this,[=,this]{
        if(dirty()){message->setText("请先写入修改，或读取设备配置以放弃修改。");return;}
        if(!*firmwareUpdateConfirmed && StudioDialog::question(this,"更新固件","将下载并校验最新固件，使用 USB 烧录。继续？",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        *firmwareUpdateConfirmed=false;
        clearFirmwareFiles();
        if(firmwareProcess.state()!=QProcess::NotRunning){message->setText("固件更新已在进行中。");return;}
        auto* dialog=new QDialog(window());
        firmwareDialog=dialog;
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setWindowTitle("Orbi 固件更新");
        dialog->setMinimumWidth(680);
        auto* dialogLayout=StudioDialog::layoutFor(*dialog);
        dialogLayout->addLayout(StudioDialog::heading("正在更新固件","请保持连接，刷写完成后设备会自动重启。",":/art/dialog-info.svg"));
        firmwareProgressLabel=new QLabel("正在连接 GitHub…");
        firmwareProgressLabel->setWordWrap(true);
        dialogLayout->addWidget(firmwareProgressLabel);
        auto* progressRow=new QHBoxLayout;
        progressRow->setSpacing(18);
        auto* totalProgressLabel=new QLabel("总进度");
        totalProgressLabel->setFixedWidth(54);
        progressRow->addWidget(totalProgressLabel);
        firmwareProgress=new QProgressBar;
        firmwareProgress->setRange(0,100);
        firmwareProgress->setValue(0);
        progressRow->addWidget(firmwareProgress,1,Qt::AlignVCenter);
        dialogLayout->addLayout(progressRow);
        dialogLayout->addWidget(new QLabel("烧录日志"));
        firmwareLog=new QPlainTextEdit;
        firmwareLog->setReadOnly(true);
        firmwareLog->setObjectName("FirmwareLog");
        firmwareLog->setMaximumBlockCount(400);
        firmwareLog->setMinimumHeight(130);
        firmwareLog->setMaximumHeight(220);
        firmwareLog->setStyleSheet("QPlainTextEdit#FirmwareLog { font-size:10px; }");
        dialogLayout->addWidget(firmwareLog);
        dialog->show();
        firmwareUpdate->setEnabled(false);
        message->setText("正在下载固件并校验 SHA-256…");
        auto* network=new QNetworkAccessManager(dialog);
        auto files=std::make_shared<QMap<QString,QByteArray>>();
        auto names=std::make_shared<QStringList>(QStringList{"bootloader.bin","partition-table.bin","ota_data_initial.bin","Orbi.bin","SHA256SUMS.txt"});
        auto output=std::make_shared<QString>();
        auto firmwareTag=std::make_shared<QString>();
        auto phase=std::make_shared<int>(0);
        auto python=std::make_shared<QString>();
        auto flashSizes=std::make_shared<QVector<qint64>>();
        auto beginBoot=std::make_shared<std::function<void()>>();
        auto startFlash=std::make_shared<std::function<void()>>();
        *startFlash=[this,message,firmwareUpdate,output,phase,python,flashSizes]{
            *phase=3;
            firmwareProgressLabel->setText("正在连接 USB 下载器并擦写固件…");
            firmwareProgress->setRange(0,100);firmwareProgress->setValue(72);
            firmwareLog->clear();
            QStringList args{"-m","esptool","--chip","esp32s3","--before","default-reset","--after","hard-reset","write-flash","--flash-mode","dio","--flash-freq","80m","--flash-size","8MB"};
            args<<"0x0";
            const auto dir=QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)+"/OrbiFirmware");
            *flashSizes={QFileInfo(dir.filePath("bootloader.bin")).size(),QFileInfo(dir.filePath("partition-table.bin")).size(),QFileInfo(dir.filePath("ota_data_initial.bin")).size(),QFileInfo(dir.filePath("Orbi.bin")).size()};
            args<<dir.filePath("bootloader.bin")<<"0x8000"<<dir.filePath("partition-table.bin")<<"0xf000"<<dir.filePath("ota_data_initial.bin")<<"0x20000"<<dir.filePath("Orbi.bin");
            firmwareProcess.start(*python,args);
        };
        *beginBoot=[this,message,run,startFlash]{
            firmwareProgressLabel->setText("固件校验通过，进入下载模式…");
            firmwareProgress->setRange(0,100);firmwareProgress->setValue(70);
            message->setText("固件校验通过，设备正在进入下载模式…");
            run({},QByteArray(1,char(enterDownloadOpcode)));
            QTimer::singleShot(2500,this,[startFlash]{(*startFlash)();});
        };
        firmwareProcess.setProcessChannelMode(QProcess::MergedChannels);
        connect(&firmwareProcess,&QProcess::readyRead,this,[this,output,phase,flashSizes]{
            const auto text=QString::fromLocal8Bit(firmwareProcess.readAll()).trimmed();
            if(text.isEmpty())return;
            *output+=text+"\n";
            const auto lines=text.split(QRegularExpression("[\\r\\n]+"),Qt::SkipEmptyParts);
            for(const auto& line:lines){
                const auto addressMatch=QRegularExpression("Writing at 0x([0-9a-fA-F]+)").match(line);
                if(*phase==3 && addressMatch.hasMatch() && !flashSizes->isEmpty()){
                    bool addressValid=false;
                    const quint64 address=addressMatch.captured(1).toULongLong(&addressValid,16);
                    if(addressValid){
                        const QVector<quint64> starts{0x0,0x8000,0xf000,0x20000};
                        qint64 completed=0;
                        qint64 total=0;
                        for(const auto size:*flashSizes)total+=size;
                        for(qsizetype i=0;i<flashSizes->size();++i){
                            const quint64 start=starts[i];
                            const quint64 end=start+quint64(flashSizes->at(i));
                            if(address>=start && address<=end){
                                completed+=qint64(address-start);
                                break;
                            }
                            completed+=flashSizes->at(i);
                        }
                        if(total>0)firmwareProgress->setValue(72+qBound(0,int(completed*28/total),28));
                    }
                }else if(!line.isEmpty()){
                    firmwareLog->appendPlainText(line);
                }
            }
        });
        connect(&firmwareProcess,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,message,firmwareUpdate,output,phase,beginBoot,startFlash]{
            const int code=firmwareProcess.exitCode();
            const auto status=firmwareProcess.exitStatus();
            if(status!=QProcess::NormalExit||code!=0){
                if(*phase==1){
                    *phase=2;*output={};firmwareProgressLabel->setText("正在安装 esptool 到当前用户 Python 环境…");firmwareProgress->setValue(67);
                    firmwareProcess.start(QStandardPaths::findExecutable("python.exe"),{"-m","pip","install","--user","--disable-pip-version-check","esptool"});return;
                }
                firmwareUpdate->setEnabled(true);
                firmwareProgressLabel->setText(*phase==3?"固件刷写失败，详细信息见下方日志。":"esptool 安装失败，详细信息见下方日志。");
                message->setText((*phase==3?"固件刷写失败，设备可能需要重新进入下载模式后重试。":"esptool 安装失败，设备尚未进入下载模式。"));
                clearFirmwareFiles();
                return;
            }
            if(*phase==1||*phase==2){
                *output={};
                if(*phase==2){firmwareProgress->setRange(0,100);firmwareProgress->setValue(69);firmwareProgressLabel->setText("esptool 已安装，将开始写入设备…");}
                (*beginBoot)();return;
            }
            firmwareUpdate->setEnabled(true);firmwareProgress->setValue(100);firmwareProgressLabel->setText("固件刷写完成，可以关闭此窗口。");message->setText("固件刷写完成。");
            clearFirmwareFiles();
        });
        auto downloadNext=std::make_shared<std::function<void(int)>>();
        *downloadNext=[this,network,files,names,downloadNext,beginBoot,message,firmwareUpdate,firmwareTag,python,phase](int index){
            if(index>=names->size()){
                firmwareProgressLabel->setText("下载完成，正在校验固件文件…");firmwareProgress->setValue(60);
                QMap<QString,QByteArray> expected;
                const auto lines=QString::fromUtf8(files->value("SHA256SUMS.txt")).split('\n',Qt::SkipEmptyParts);
                for(const auto& line:lines){const auto parts=line.simplified().split(' ');if(parts.size()==2){auto filename=parts[1];filename.remove('*');expected.insert(filename,parts[0].toLower().toUtf8());}}
                for(const auto& name:std::as_const(*names).mid(0,4)){
                    const auto actual=QCryptographicHash::hash(files->value(name),QCryptographicHash::Sha256).toHex();
                    if(expected.value(name)!=actual){firmwareProgressLabel->setText("校验失败："+name+" 的 SHA-256 不匹配。设备尚未进入下载模式。");message->setText("固件校验失败，设备未更改。");firmwareUpdate->setEnabled(true);clearFirmwareFiles();return;}
                }
                firmwareProgress->setValue(65);
                const auto dir=QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)+"/OrbiFirmware");QDir().mkpath(dir.absolutePath());
                for(auto it=files->cbegin();it!=files->cend();++it){QFile file(dir.filePath(it.key()));if(!file.open(QIODevice::WriteOnly)||file.write(it.value())!=it.value().size()){firmwareProgressLabel->setText("无法保存已校验的固件文件："+it.key());firmwareUpdate->setEnabled(true);clearFirmwareFiles();return;}file.close();}
                *python=QStandardPaths::findExecutable("python.exe");
                if(python->isEmpty())*python=QStandardPaths::findExecutable("python");
                if(python->isEmpty()){firmwareProgressLabel->setText("固件已下载校验，但未找到 Python。设备尚未进入下载模式。");firmwareUpdate->setEnabled(true);clearFirmwareFiles();return;}
                firmwareProgressLabel->setText("固件校验通过，正在检查 esptool…");firmwareProgress->setValue(65);*phase=1;firmwareProcess.start(*python,{"-m","esptool","version"});return;
            }
            const auto name=names->at(index);
            const auto url=QUrl(QStringLiteral("https://github.com/WilliTourt/Orbi-SpaceMouse/releases/download/%1/%2").arg(*firmwareTag,name));
            QNetworkRequest request(url);request.setRawHeader("User-Agent","OrbiStudio");request.setTransferTimeout(120000);request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
            auto* reply=network->get(request);
            connect(reply,&QNetworkReply::downloadProgress,this,[this,name,index](qint64 received,qint64 total){if(total>0){const int percent=qBound(0,int(received*100/total),100);firmwareProgress->setRange(0,100);firmwareProgress->setValue(index*12+percent*12/100);firmwareProgressLabel->setText(QString("正在下载 %1 · %2 / %3 KB").arg(name).arg(received/1024).arg(total/1024));}});
            connect(reply,&QNetworkReply::finished,this,[this,reply,files,name,index,downloadNext,message,firmwareUpdate]{
                const auto data=reply->readAll();const auto error=reply->error();reply->deleteLater();
                if(error!=QNetworkReply::NoError||data.isEmpty()){
                    const int http=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    firmwareProgressLabel->setText(QString("固件附件下载失败：%1\nQt 网络错误：%2\nHTTP 状态：%3\n%4\n%5").arg(name).arg(int(error)).arg(http?QString::number(http):QStringLiteral("无")).arg(reply->errorString(),reply->url().toString()));
                    message->setText("固件下载失败，设备未更改。");firmwareUpdate->setEnabled(true);clearFirmwareFiles();return;
                }
                files->insert(name,data);(*downloadNext)(index+1);
            });
        };
        firmwareProgressLabel->setText("正在查询 GitHub 固件版本…");
        QNetworkRequest releaseRequest(QUrl("https://github.com/WilliTourt/Orbi-SpaceMouse/releases.atom"));
        releaseRequest.setRawHeader("User-Agent","OrbiStudio");releaseRequest.setTransferTimeout(20000);releaseRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
        auto* releaseReply=network->get(releaseRequest);
        connect(releaseReply,&QNetworkReply::finished,this,[this,releaseReply,downloadNext,firmwareTag,firmwareUpdate,message]{
            const auto data=releaseReply->readAll();const auto error=releaseReply->error();releaseReply->deleteLater();
            if(error!=QNetworkReply::NoError){
                const int http=releaseReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                firmwareProgressLabel->setText(QString("GitHub Release 订阅请求失败\nQt 网络错误：%1\nHTTP 状态：%2\n%3\n%4").arg(int(error)).arg(http?QString::number(http):QStringLiteral("无")).arg(releaseReply->errorString(),releaseReply->url().toString()));
                message->setText("固件版本查询失败，设备未更改。");firmwareUpdate->setEnabled(true);return;
            }
            const QString feed=QString::fromUtf8(data);
            const auto match=QRegularExpression(QStringLiteral("/releases/tag/(fw-v[^\\\"\\s<]+)")).match(feed);
            if(match.hasMatch())*firmwareTag=match.captured(1);
            if(firmwareTag->isEmpty()){firmwareProgressLabel->setText("GitHub 上没有找到 fw-v* 固件 Release。");message->setText("固件下载失败，设备未更改。");firmwareUpdate->setEnabled(true);return;}
            firmwareProgressLabel->setText("正在下载固件 " + *firmwareTag + "…");firmwareProgress->setValue(0);(*downloadNext)(0);
        });
    });
    populate({});
    }
};
}
QWidget* createDeviceConfig(QWidget* parent, ConfigReceived received, bool lighting){
    return new ConfigPage(parent,std::move(received),lighting);
}
void loadDeviceSnapshot(QWidget* page,const DeviceSnapshot& snapshot){
    if(page)static_cast<ConfigPage*>(page)->load(snapshot);
}

void setConfigDegrees(QWidget* page,bool degrees){
    if(page)for(auto& update:static_cast<ConfigPage*>(page)->unitControls)update(degrees);
}
