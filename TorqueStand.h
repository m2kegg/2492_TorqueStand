#ifndef TORQUESTAND_H
#define TORQUESTAND_H

#include <QObject>
#include <QMap>
#include <QModbusRtuSerialClient>
#include <QSerialPort>

struct SerialSettings {
    QString   portName;
    int       baudRate   = QSerialPort::Baud9600;
    QSerialPort::DataBits dataBits = QSerialPort::Data8;
    QSerialPort::Parity   parity   = QSerialPort::NoParity;
    QSerialPort::StopBits stopBits = QSerialPort::OneStop;
};

struct DynReadings {
    float torque   = 0.0f;
    float speed    = 0.0f;
    float power    = 0.0f;
};

struct CurrentSourceReadings {
    float measured  = 0.0f;  // мА
};

class TorqueStand : public QObject
{
    Q_OBJECT

public:
    explicit TorqueStand(QObject *parent = nullptr);
    ~TorqueStand() override;

    bool connectSensor(const SerialSettings &settings, int slaveAddress = 1);
    bool connectCurrentSource(const SerialSettings &settings, int slaveAddress = 2);
    void disconnectAll();

    bool isSensorConnected()        const;
    bool isCurrentSourceConnected() const;

    void readSensor();
    void readCurrentSource();
    void writeCurrent(float milliamps);
    void writeControlMode(bool modbusControl); // true → ModBus (0x06=1), false → ручное (0x06=0)

signals:
    void sensorDataReady(const DynReadings &data);
    void currentSourceDataReady(const CurrentSourceReadings &data);
    void currentWritten(float milliamps);
    void errorOccurred(const QString &device, const QString &message);

private:
    QModbusRtuSerialClient *clientForPort(const SerialSettings &settings);

    QModbusReply *sendReadRequest(QModbusRtuSerialClient *client,
                                  int slaveAddress,
                                  int startReg,
                                  quint16 count);

    /// Combine two 16-bit registers into a signed 32-bit integer (big-endian word order)
    static float registersToFloat(quint16 reg0, quint16 reg1);

    QMap<QString, QModbusRtuSerialClient *> m_clients;

    QModbusRtuSerialClient *m_sensorClient        = nullptr;
    QModbusRtuSerialClient *m_currentSourceClient  = nullptr;

    int m_sensorSlaveAddr        = 1;
    int m_currentSourceSlaveAddr = 2;
    bool m_modbusControlActive   = false;
};

#endif // TORQUESTAND_H