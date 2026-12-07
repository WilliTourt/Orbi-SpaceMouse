#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Storage.Streams.h>
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QDialog>
#include <QTabWidget>
#include <QLineEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QColorDialog>
#include <QMessageBox>
#include <QScrollArea>
#include <QTimer>
#include <bit>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QPushButton>
#include <QtEndian>
#include <condition_variable>
#include "DeviceConfig.h"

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
void write(const GattCharacteristic& c,const QByteArray& packet) {
    DataWriter writer;
    auto* start=reinterpret_cast<const uint8_t*>(packet.constData());
    writer.WriteBytes({start,start+packet.size()});
    check(c.WriteValueAsync(writer.DetachBuffer(),GattWriteOption::WriteWithResponse).get());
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
    bool invalid=false;
    void receive(bool config,const QByteArray& data){
        std::lock_guard guard(lock);
        if(config){
            if(expected!=1) return;
            if(data.size()<3 || qFromLittleEndian<quint16>(data.data())!=blob.size() ||
                blob.size()+data.size()-2>120) invalid=true;
            else blob+=data.mid(2);
        } else if(data.size()==2 && quint8(data[0])==expected) result=quint8(data[1]);
        changed.notify_all();
    }
    void begin(int cmd){
        std::lock_guard guard(lock);
        expected=cmd; result=-1; invalid=false; blob.clear();
    }
    QByteArray wait(){
        std::unique_lock guard(lock);
        require(changed.wait_for(guard,6s,[&]{return invalid || result>0 ||
            (result==0 && (expected!=1 || blob.size()==120));}),"设备应答超时，请重新读取");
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
using Edits = QMap<int,QByteArray>;
Result exchange(QString previousId, Edits edits, QByteArray command){
    static std::mutex transaction;
    std::lock_guard serialize(transaction);
    Result r;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment(){winrt::uninit_apartment();} } apartment;
        auto devices=DeviceInformation::FindAllAsync(GattDeviceService::GetDeviceSelectorFromUuid(uuid(1))).get();
        require(devices.Size()<=1,"发现多个 Orbi 配置服务，请只连接目标设备");
        GattDeviceService service{nullptr};
        if(devices.Size()){
            service=GattDeviceService::FromIdAsync(devices.GetAt(0).Id()).get();
        }
        if(!service){
            auto paired=DeviceInformation::FindAllAsync(
                BluetoothLEDevice::GetDeviceSelectorFromPairingState(true)).get();
            for(auto info:paired){
                auto peripheral=BluetoothLEDevice::FromIdAsync(info.Id()).get();
                if(!peripheral || peripheral.ConnectionStatus()!=BluetoothConnectionStatus::Connected) continue;
                auto found=peripheral.GetGattServicesForUuidAsync(uuid(1),BluetoothCacheMode::Uncached).get();
                if(found.Status()!=GattCommunicationStatus::Success || !found.Services().Size()) continue;
                require(!service,"发现多个已连接的 Orbi，请只连接目标设备");
                service=found.Services().GetAt(0);
            }
        }
        require(bool(service),"未发现 Orbi 配置服务，请确认设备已连接并运行配置固件");
        r.id=QString::fromWCharArray(service.DeviceId().c_str());
        require(previousId.isEmpty() || previousId==r.id,"设备已更换，请重新读取配置");
        auto chars=service.GetCharacteristicsAsync(BluetoothCacheMode::Uncached).get();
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
            check(c.WriteClientCharacteristicConfigurationDescriptorAsync(
                GattClientCharacteristicConfigurationDescriptorValue::Notify).get());
        auto snapshot=status.ReadValueAsync(BluetoothCacheMode::Uncached).get();
        check(snapshot.Status());
        r.status=bytes(snapshot.Value());
        require(r.status.size()==16,"设备状态长度错误");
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
            if(opcode==6 || opcode==7) return r;
        }
        r.config=read();
        if(!edits.isEmpty()){
            auto updated=r.config;
            for(auto it=edits.cbegin();it!=edits.cend();++it)
                updated.replace(10+it.key(),it.value().size(),it.value());
            qToLittleEndian<quint16>(crc(updated),updated.data()+118);
            inbox->begin(0);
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
void readDeviceBattery(QWidget* context,std::function<void(int,bool)> received){
    auto* watcher=new QFutureWatcher<std::pair<int,bool>>(context);
    QObject::connect(watcher,&QFutureWatcher<std::pair<int,bool>>::finished,context,[watcher,received]{
        auto [percent,charging]=watcher->result();
        received(percent,charging);
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([]{
        try {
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
                        if(snapshot.Status()==GattCommunicationStatus::Success && snapshot.Value().Length()==16)
                            charging=(snapshot.Value().data()[6]&2)!=0;
                    }
                    return std::pair{percent,charging};
                }
            }
        } catch(const winrt::hresult_error&) {}
        return std::pair{-1,false};
    }));
}

void readLightingConfig(QWidget* context, ConfigReceived received){
    auto* watcher=new QFutureWatcher<Result>(context);
    QObject::connect(watcher,&QFutureWatcher<Result>::finished,context,[watcher,received]{
        const Result result=watcher->result();
        watcher->deleteLater();
        received(result.error.isEmpty() ? result.config : QByteArray{});
    });
    watcher->setFuture(QtConcurrent::run(exchange,QString{},Edits{},QByteArray{}));
}

namespace {
class ConfigPage final : public QWidget {
    QString id;
    QByteArray pending;
    QVector<Field> fields;
    QFutureWatcher<Result> watcher;
public:
    ConfigPage(QWidget* parent, ConfigReceived received, bool lighting, QWidget* resetControls) : QWidget(parent) {
    auto* layout=new QVBoxLayout(this);
    auto* message=new QLabel("正在读取设备配置…");
    message->setWordWrap(true);
    layout->setContentsMargins(0,0,0,0);
    auto* tabs=new QScrollArea;
    tabs->setWidgetResizable(true);
    auto* sections=new QWidget;
    auto* column=new QVBoxLayout(sections);
    column->setSpacing(lighting?18:40);
    column->setContentsMargins(0,20,12,22);
    column->addWidget(message);
    tabs->setWidget(sections);
    layout->addWidget(tabs,1);
    QList<QWidget*> deviceSections;
    auto page=[&](QString title){
        auto* body=new QWidget;
        auto* form=new QFormLayout(body);
        form->setContentsMargins(0,0,0,0);
        form->setHorizontalSpacing(lighting?12:30);
        form->setVerticalSpacing(lighting?14:18);
        auto* heading=new QLabel(title);
        heading->setObjectName("SectionHeading");
        if(lighting && title=="灯光")delete heading;else form->insertRow(0,heading);
        body->setObjectName("ConfigSection");
        column->addWidget(body);
        deviceSections.append(body);
        body->setVisible(lighting == (title == "灯光"));
        return form;
    };
    auto* form=page("摇杆");
    auto numeric=[&](QString label,int offset,int size,int lo,int hi,QString unit,int step=1){
        auto* spin=new QSpinBox;
        spin->setRange(lo,hi);spin->setSingleStep(step);spin->setSuffix(unit);
        form->addRow(label,spin);
        fields.append({offset,size,[spin](auto b){spin->setValue(number(b));},
            [spin,size]{return integerBytes(spin->value(),size);}});
        return spin;
    };
    auto decimal=[&](QString label,int offset,double lo,double hi,int digits,QString unit){
        auto* spin=new QDoubleSpinBox;
        spin->setDecimals(digits);spin->setRange(lo,hi);spin->setSuffix(unit);
        spin->setSingleStep(std::pow(10.,1-digits));
        form->addRow(label,spin);
        fields.append({offset,4,[spin](auto b){spin->setValue(real(b));},
            [spin]{return integerBytes(std::bit_cast<quint32>(float(spin->value())),4);}});
    };
    auto flags=[&](QString label,int offset,QStringList names){
        auto* row=new QHBoxLayout;
        QList<QCheckBox*> boxes;
        for(const auto& name:names){
            auto* box=new QCheckBox(name);row->addWidget(box);boxes.append(box);
        }
        form->addRow(label,row);
        fields.append({offset,1,[boxes](auto b){
            for(int i=0;i<boxes.size();++i)boxes[i]->setChecked(number(b)&(1<<i));
        },[boxes]{
            int mask=0;
            for(int i=0;i<boxes.size();++i)if(boxes[i]->isChecked())mask|=1<<i;
            return integerBytes(mask,1);
        }});
    };
    auto choice=[&](QString label,int offset,QStringList names){
        auto* combo=new QComboBox;combo->addItems(names);form->addRow(label,combo);
        fields.append({offset,1,[combo](auto b){combo->setCurrentIndex(number(b));},
            [combo]{return integerBytes(combo->currentIndex(),1);}});
    };
    auto color=[&](QString label,int offset){
        auto* b=new QPushButton;
        auto set=[b](QColor c){
            b->setText(c.name().toUpper());
            b->setStyleSheet(QString("background:%1;color:%2;padding:8px 14px")
                .arg(c.name(),c.lightness()>140?"black":"white"));
        };
        QObject::connect(b,&QPushButton::clicked,this,[this,b,set]{
            auto c=QColorDialog::getColor(QColor(b->text()),this,"选择灯光颜色");
            if(c.isValid())set(c);
        });
        form->addRow(label,b);
        fields.append({offset,4,[set](auto raw){set(QColor::fromRgb(number(raw)));},
            [b]{return integerBytes(QColor(b->text()).rgb()&0xffffff,4);}});
    };
    decimal("位移死区",0,.005,.5,4," mm");
    decimal("旋转死区",4,.0005,.05,5," rad");
    decimal("位移满量程",8,.5,5,3," mm");
    decimal("旋转满量程",12,.05,.5,4," rad");
    flags("反向轴",16,{"X","Y","Z","Rx","Ry","Rz"});
    if(resetControls){
        auto* local=new QFormLayout;
        local->setContentsMargins(0,0,0,0);
        local->addRow("应用配置",resetControls);
        column->addLayout(local);
    }
    form=page("灯光");
    flags("灯环",17,{"启用"});
    numeric("亮度",18,1,1,100," %");
    decimal("伽马",20,1,4,2,"");
    for(int i=0;i<3;++i)numeric(QString("白平衡 · %1").arg(QStringList{"红","绿","蓝"}[i]),24+i,1,0,255,"");
    choice("摇杆灯效",32,{"常亮单色","单色呼吸","单色呼吸波","静态彩虹","旋转彩虹","单色跟随倾斜","彩虹跟随倾斜"});
    color("单色灯光",28);
    flags("按键闪光",33,{"启用"});flags("触发按键",34,{"左键","右键"});
    numeric("闪光时长",36,2,0,2000," ms");
    color("闪光颜色",40);
    flags("板载指示灯",44,{"启用"});
    form=page("连接");
    choice("HID 传输",45,{"自动","仅 BLE","仅 USB（当前固件未实现）"});
    auto* name=new QLineEdit;
    form->addRow("设备名称（重启生效）",name);
    fields.append({46,16,[name](auto b){name->setText(QString::fromUtf8(b.split('\0').first()));},
        [name]{return name->text().toUtf8().leftJustified(16,0);}});
    auto* pairing=numeric("配对窗口",62,2,0,600," s");
    numeric("加密超时",64,2,500,30000," ms");
    form=page("电源");
    auto* charge=numeric("充电电流",66,2,300,1800," mA",100);
    form=page("状态");
    auto* status=new QLabel;status->setWordWrap(true);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(status);
    form=page("维护");
    QList<QPushButton*> commands;
    const QStringList labels={"恢复出厂配置","保存当前设备配置","重新标定","打开配对窗口","清除蓝牙绑定","重启设备"};
    for(const auto& label:labels){auto* b=new QPushButton(label);b->setObjectName("Command");form->addRow(b);commands.append(b);}
    auto* bottom=new QHBoxLayout;
    auto* refresh=new QPushButton("重新读取");
    auto* save=new QPushButton("应用到设备");
    bottom->addStretch();bottom->addWidget(refresh);bottom->addWidget(save);if(lighting)layout->addLayout(bottom);else column->addLayout(bottom);

    auto run=[=,this](Edits edits,QByteArray cmd){
        if(watcher.isRunning())return;
        pending=cmd;
        for(auto* group:deviceSections)group->setEnabled(false);refresh->setEnabled(false);save->setEnabled(false);
        message->setText(!cmd.isEmpty()?"正在发送设备命令…":edits.isEmpty()?"正在读取设备配置…":"正在写入并校验…");
        watcher.setFuture(QtConcurrent::run(exchange,id,edits,cmd));
    };
    QObject::connect(&watcher,&QFutureWatcher<Result>::finished,this,[=,this]{
        auto r=watcher.result();refresh->setEnabled(true);
        if(!r.error.isEmpty()){message->setText(r.error);return;}
        if(r.config.isEmpty()){message->setText("设备已确认命令。重新连接后可读取配置。");return;}
        id=r.id;
        received(r.config);
        for(auto& f:fields){
            f.show(r.config.mid(10+f.offset,f.size));
            f.displayed=f.value();
        }
        const auto& s=r.status;
        const QStringList states={"启动","自检","标定中","配对中","运行","待机","故障"};
        const QStringList led={"灭","待机","配对","就绪","标定","低电","充电","错误"};
        QStringList flags;
        const QStringList flagNames={"USB 已插入","充电中","链路已加密","已订阅 HID","标定有效","配对窗口开启"};
        for(int i=0;i<flagNames.size();++i)if(quint8(s[6])&(1<<i))flags<<flagNames[i];
        QStringList magnets,zero;
        for(int i=0;i<3;++i)magnets<<QString::number(real(r.config.mid(82+i*4,4)),'f',1);
        for(int i=0;i<6;++i)zero<<QString::number(real(r.config.mid(94+i*4,4)),'g',4);
        status->setText(QString("状态快照　%1　·　%2\n灯效状态　%3　·　用户灯效 %4\n运行时间　%5 分钟　·　配对剩余 %6 秒\n连接间隔　%7 ms　·　报告周期 %8 ms\n传感器残差　%9\n标定　%10\n磁铁剩磁　%11 mT\n六轴零点　%12")
            .arg(states.value(quint8(s[3]),"未知"),flags.join(" / "),led.value(quint8(s[4]),"未知"))
            .arg(quint8(s[5])).arg(number(s.mid(8,2))).arg(quint8(s[7])).arg(quint8(s[14])).arg(quint8(s[15]))
            .arg(real(s.mid(10,4)),0,'f',2).arg(r.config[78]?"有效":"未标定",magnets.join(" / "),zero.join(" / ")));
        message->setText(QString("%1　·　固件 %2.%3.%4").arg(pending.isEmpty()?"已同步设备配置":"设备已确认命令")
            .arg(quint8(s[0])).arg(quint8(s[1])).arg(quint8(s[2])));
        for(auto* group:deviceSections)group->setEnabled(true);save->setEnabled(true);
    });
    auto dirty=[this]{return std::any_of(fields.begin(),fields.end(),[](const Field& f){return f.value()!=f.displayed;});};
    QObject::connect(refresh,&QPushButton::clicked,this,[=,this]{
        if(save->isEnabled() && dirty() && QMessageBox::question(this,"重新读取","放弃尚未写入的修改？")!=QMessageBox::Yes)return;
        id.clear();run({},{});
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
        if(dirty()){message->setText("请先写入修改，或重新读取以放弃修改。");return;}
        const int opcode=i+2;
        if(opcode==2 || opcode==6 || opcode==7){
            if(QMessageBox::question(this,labels[i],"确认"+labels[i]+"？",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        }
        QByteArray cmd(1,char(opcode));
        if(opcode==5)cmd+=integerBytes(pairing->value(),2);
        run({},cmd);
    });
    run({},{});
    }
};
}
QWidget* createDeviceConfig(QWidget* parent, ConfigReceived received, bool lighting, QWidget* resetControls){
    return new ConfigPage(parent,std::move(received),lighting,resetControls);
}
