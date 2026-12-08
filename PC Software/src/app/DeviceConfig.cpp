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
#include <QCheckBox>
#include <QComboBox>
#include "ColorEditor.h"
#include <QMessageBox>
#include <QScrollArea>
#include <QTimer>
#include <bit>
#include <QFormLayout>
#include <QLabel>
#include "ConfigSpinBox.h"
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
        received(result.error.isEmpty() ? DeviceSnapshot{result.config,result.status,result.id} : DeviceSnapshot{});
    });
    watcher->setFuture(QtConcurrent::run(exchange,QString{},Edits{},QByteArray{}));
}

namespace {
class ConfigPage final : public QWidget {
    QString id;
    QByteArray pending;
    QVector<Field> fields;
    QFutureWatcher<Result> watcher;
    int generation=0,requestGeneration=0;
public:
    std::function<void(const DeviceSnapshot&)> populate;
    void load(const DeviceSnapshot& snapshot){++generation;pending.clear();populate(snapshot);}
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
        auto* spin=new ConfigSpinBox<QSpinBox>;
        spin->setRange(lo,hi);spin->setSingleStep(step);spin->setSuffix(unit);
        spin->setFixedWidth(146);
        form->addRow(label,spin);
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
        form->addRow(label,spin);
        form->setAlignment(spin,Qt::AlignRight);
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
        auto* editor=new ColorEditor(label);
        form->addRow(editor);
        fields.append({offset,4,[editor](auto raw){editor->setColor(QColor::fromRgb(number(raw)));},
            [editor]{return integerBytes(editor->color().rgb() & 0xffffff,4);}});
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
    choice("摇杆灯效",32,{"常亮单色","单色呼吸","单色呼吸波","静态彩虹","旋转彩虹","单色跟随倾斜","彩虹跟随倾斜"});
    color("单色灯光",28);
    flags("按键闪光",33,{"启用"});flags("触发按键",34,{"左键","右键"});
    numeric("闪光时长",36,2,0,2000," ms");
    color("闪光颜色",40);
    decimal("伽马",20,1,4,2,"");
    for(int i=0;i<3;++i)numeric(QString("白平衡 · %1").arg(QStringList{"红","绿","蓝"}[i]),24+i,1,0,255,"");
    flags("板载指示灯",44,{"启用"});
    form=page("连接");
    choice("HID 传输",45,{"自动","仅 BLE","仅 USB（当前固件未实现）"});
    auto* name=new QLineEdit;
    name->setObjectName("DeviceNameInput");
    auto* nameField=new QWidget;
    nameField->setObjectName("NameField");
    nameField->setFixedSize(228,38);
    auto* nameLayout=new QHBoxLayout(nameField);
    nameLayout->setContentsMargins(14,0,14,0);
    name->setFrame(false);
    nameLayout->addWidget(name);
    form->addRow("设备名称（重启生效）",nameField);
    form->setAlignment(nameField,Qt::AlignRight);
    fields.append({46,16,[name](auto b){name->setText(QString::fromUtf8(b.split('\0').first()));},
        [name]{return name->text().toUtf8().leftJustified(16,0);}});
    auto* pairing=numeric("配对窗口",62,2,0,600," s");
    numeric("加密超时",64,2,500,30000," ms");
    form=page("电源");
    auto* charge=numeric("充电电流",66,2,300,1800," mA",100);
    form=page("状态");
    auto* statusSection=form->parentWidget();
    column->removeWidget(statusSection);
    column->insertWidget(1,statusSection);
    auto* badges=new QHBoxLayout;
    badges->setSpacing(9);
    QList<QLabel*> icons;
    const QStringList symbols={"run","usb","charge","lock","calib","pair","hid","lamp"};
    const QStringList captions={"运行","USB","充电","加密","标定","配对","HID","指示灯"};
    for(int i=0;i<symbols.size();++i){
        auto* badge=new QLabel;
        badge->setFixedSize(34,34);
        badge->setAlignment(Qt::AlignCenter);
        badge->setPixmap(QIcon(":/art/status-"+symbols[i]+".svg").pixmap(QSize(22,22),devicePixelRatioF()));
        auto* item=new QVBoxLayout;
        item->setSpacing(4);
        item->addWidget(badge,0,Qt::AlignHCenter);
        auto* label=new QLabel(captions[i]);
        label->setAlignment(Qt::AlignCenter);
        item->addWidget(label);
        badges->addLayout(item);
        icons.append(badge);
    }
    badges->addStretch();
    form->addRow(badges);
    const QStringList metrics={"运行时间","用户灯效","连接间隔","报告周期","传感器残差","配对窗口","磁铁剩磁","六轴零点"};
    auto* grid=new QGridLayout;
    grid->setHorizontalSpacing(20);grid->setVerticalSpacing(12);
    QList<QLabel*> values;
    for(int i=0;i<metrics.size();++i){
        int row=i<6?i/2:3+i-6;
        int col=i<6?(i%2)*2:0;
        auto* caption=new QLabel(metrics[i]);caption->setObjectName("SectionHeading");
        auto* value=new QLabel;value->setWordWrap(true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        grid->addWidget(caption,row,col);grid->addWidget(value,row,col+1,1,i<6?1:3);
        values.append(value);
    }
    grid->setColumnStretch(1,1);grid->setColumnStretch(3,1);
    form->addRow(grid);
    form=page("维护");
    QList<QPushButton*> commands;
    const QStringList labels={"恢复出厂配置","保存当前设备配置","重新标定","打开配对窗口","清除蓝牙绑定","重启设备"};
    for(const auto& label:labels){auto* b=new HoverButton(label);b->setObjectName("Command");form->addRow(b);commands.append(b);}
    auto* bottom=new QHBoxLayout;
    auto* refresh=new HoverButton("重新读取");
    auto* save=new HoverButton("应用到设备");
    bottom->setContentsMargins(0,6,12,8);
    bottom->addStretch();bottom->addWidget(refresh);bottom->addWidget(save);layout->addLayout(bottom);

    auto run=[=,this](Edits edits,QByteArray cmd){
        if(watcher.isRunning())return;
        requestGeneration=generation;
        pending=cmd;
        for(auto* group:deviceSections)group->setEnabled(false);refresh->setEnabled(false);save->setEnabled(false);
        message->setText(!cmd.isEmpty()?"正在发送设备命令…":edits.isEmpty()?"正在读取设备配置…":"正在写入并校验…");
        watcher.setFuture(QtConcurrent::run(exchange,id,edits,cmd));
    };
    populate=[=,this](const DeviceSnapshot& r){
        refresh->setEnabled(true);
        if(r.config.isEmpty()){
            id.clear();save->setEnabled(false);
            for(auto* value:values)value->setText("—");
            for(auto* icon:icons){icon->setStyleSheet("background:#e4e8e6;color:#687570;border-radius:10px;");icon->setToolTip("等待读取");}
            for(auto* group:deviceSections)group->setEnabled(false);
            message->setText("等待同步设备配置");return;
        }
        id=r.id;
        for(auto& f:fields){
            f.show(r.config.mid(10+f.offset,f.size));
            f.displayed=f.value();
        }
        const auto& s=r.status;
        const QStringList states={"启动","自检","标定中","配对中","运行","待机","故障"};
        const QStringList led={"灭","待机","配对","就绪","标定","低电","充电","错误"};
        const int bits=quint8(s[6]);
        const QStringList active={"USB 已插入","正在充电","链路已加密","标定有效","配对窗口已开启","HID 已订阅"};
        const QStringList inactive={"USB 未插入","未充电","链路未加密","尚未标定","配对窗口已关闭","HID 未订阅"};
        auto badge=[&](int i,const QString& text,const char* color){
            icons[i]->setToolTip(text);icons[i]->setAccessibleName(text);
            icons[i]->setStyleSheet(QString("background:%1;color:white;border-radius:10px;").arg(color));
        };
        const int state=quint8(s[3]),light=quint8(s[4]);
        badge(0,"设备 · "+states.value(state,"未知"),state==6?"#a73f47":state==4?"#16736b":"#597289");
        for(int i=0;i<6;++i){
            bool on=bits&(1<<i);
            badge(i+1,on?active[i]:inactive[i],on?"#16736b":"#687570");
        }
        badge(7,"指示灯 · "+led.value(light,"未知"),light==7?"#a73f47":light==5?"#96601c":light?"#16736b":"#687570");
        const QStringList modes={"常亮单色","单色呼吸","单色呼吸波","静态彩虹","旋转彩虹","单色跟随倾斜","彩虹跟随倾斜"};
        QStringList magnets,zero;
        for(int i=0;i<3;++i)magnets<<QString::number(real(r.config.mid(82+i*4,4)),'f',1);
        for(int i=0;i<6;++i)zero<<QString::number(real(r.config.mid(94+i*4,4)),'g',4);
        const QStringList readings={QString("%1 分钟").arg(number(s.mid(8,2))),modes.value(quint8(s[5]),"未知"),
            s[14]?QString("%1 ms").arg(quint8(s[14])):QString("无链路"),QString("%1 ms").arg(quint8(s[15])),
            QString::number(real(s.mid(10,4)),'f',2),(bits&16)?QString("剩余 %1 秒").arg(quint8(s[7])):QString("已关闭"),
            magnets.join("   /   ")+" mT",zero.count("0")==6?QString("各轴偏移均为 0"):zero.join("   /   ")};
        for(int i=0;i<values.size();++i)values[i]->setText(readings[i]);
        message->setText(QString("%1　·　固件 %2.%3.%4").arg(pending.isEmpty()?"已同步设备配置":"设备已确认命令")
            .arg(quint8(s[0])).arg(quint8(s[1])).arg(quint8(s[2])));
        for(auto* group:deviceSections)group->setEnabled(true);save->setEnabled(true);
    };
    QObject::connect(&watcher,&QFutureWatcher<Result>::finished,this,[=,this]{
        if(requestGeneration!=generation)return;
        const auto r=watcher.result();refresh->setEnabled(true);
        if(!r.error.isEmpty()){message->setText(r.error);return;}
        if(r.config.isEmpty()){message->setText("设备已确认命令。重新连接后可读取配置。");return;}
        const DeviceSnapshot snapshot{r.config,r.status,r.id};
        populate(snapshot);received(snapshot);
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
    populate({});
    }
};
}
QWidget* createDeviceConfig(QWidget* parent, ConfigReceived received, bool lighting, QWidget* resetControls){
    return new ConfigPage(parent,std::move(received),lighting,resetControls);
}
void loadDeviceSnapshot(QWidget* page,const DeviceSnapshot& snapshot){
    if(page)static_cast<ConfigPage*>(page)->load(snapshot);
}
