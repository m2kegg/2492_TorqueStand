#include "TorqueStand.h"

#include <QModbusDataUnit>
#include <QModbusReply>
#include <QVariant>
#include <QtEndian>
#include <cstring>


namespace Regs {

constexpr int DYN_TORQUE_START = 0x00;
constexpr int DYN_SPEED_START  = 0x02;
constexpr int DYN_POWER_START  = 0x04;
constexpr quint16 DYN_REG_COUNT = 2;

constexpr int CS_MEASURED_START = 0x00;
constexpr quint16 CS_REG_COUNT  = 2;

constexpr int CS_WRITE_START    = 0x00;
constexpr quint16 CS_WRITE_COUNT = 2;

constexpr int CS_CONTROL_START  = 0x06; // 0 = ручное управление, 1 = ModBus
constexpr quint16 CS_CONTROL_COUNT = 2;

}

namespace Scale {
constexpr float DYN_TORQUE = 1000.0f;  // raw → Н·м
constexpr float DYN_SPEED  = 10.0f;  // raw → об/мин
constexpr float DYN_POWER  = 1000.0f;  // raw → kW
}

TorqueStand::TorqueStand(QObject *parent)
    : QObject(parent)
{
}

TorqueStand::~TorqueStand()
{
    disconnectAll();
}


QModbusRtuSerialClient *TorqueStand::clientForPort(const SerialSettings &settings)
{
    if (m_clients.contains(settings.portName)) {
        auto *existing = m_clients.value(settings.portName);
        if (existing->state() == QModbusDevice::ConnectedState)
            return existing;
    }

    auto *client = m_clients.value(settings.portName, nullptr);
    if (!client) {
        client = new QModbusRtuSerialClient(this);
        m_clients.insert(settings.portName, client);
    }

    if (client->state() == QModbusDevice::ConnectedState)
        client->disconnectDevice();

    client->setConnectionParameter(QModbusDevice::SerialPortNameParameter, settings.portName);
    client->setConnectionParameter(QModbusDevice::SerialBaudRateParameter, settings.baudRate);
    client->setConnectionParameter(QModbusDevice::SerialDataBitsParameter, settings.dataBits);
    client->setConnectionParameter(QModbusDevice::SerialParityParameter,   settings.parity);
    client->setConnectionParameter(QModbusDevice::SerialStopBitsParameter, settings.stopBits);

    client->setTimeout(500);
    client->setNumberOfRetries(2);

    if (!client->connectDevice()) {
        emit errorOccurred("Connection",
                           QStringLiteral("Failed to open %1: %2")
                               .arg(settings.portName, client->errorString()));
        return nullptr;
    }
    return client;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Connect / disconnect
// ═══════════════════════════════════════════════════════════════════════════════

bool TorqueStand::connectSensor(const SerialSettings &settings, int slaveAddress)
{
    m_sensorSlaveAddr = slaveAddress;
    m_sensorClient = clientForPort(settings);
    return m_sensorClient != nullptr;
}

bool TorqueStand::connectCurrentSource(const SerialSettings &settings, int slaveAddress)
{
    m_currentSourceSlaveAddr = slaveAddress;
    m_currentSourceClient = clientForPort(settings);
    return m_currentSourceClient != nullptr;
}

void TorqueStand::disconnectAll()
{
    for (auto *client : m_clients) {
        if (client && client->state() == QModbusDevice::ConnectedState)
            client->disconnectDevice();
    }
}

bool TorqueStand::isSensorConnected() const
{
    return m_sensorClient
           && m_sensorClient->state() == QModbusDevice::ConnectedState;
}

bool TorqueStand::isCurrentSourceConnected() const
{
    return m_currentSourceClient
           && m_currentSourceClient->state() == QModbusDevice::ConnectedState;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Read DYN-200 sensor
// ═══════════════════════════════════════════════════════════════════════════════

void TorqueStand::readSensor()
{
    if (!isSensorConnected()) {
        emit errorOccurred("DYN-200", "Sensor not connected");
        return;
    }

    struct Ctx {
        DynReadings data;
        int pending = 3;
    };
    auto *ctx = new Ctx;

    auto handleReply = [this, ctx](QModbusReply *reply, auto setter) {
        if (reply->error() != QModbusDevice::NoError) {
            emit errorOccurred("DYN-200", reply->errorString());
        } else {
            auto units = reply->result().values();
            if (units.size() >= 2)
                setter(ctx->data, registersToFloat(units[0], units[1]));
        }
        reply->deleteLater();

        if (--ctx->pending == 0) {
            emit sensorDataReady(ctx->data);
            delete ctx;
        }
    };

    if (auto *r = sendReadRequest(m_sensorClient, m_sensorSlaveAddr,
                                  Regs::DYN_TORQUE_START, Regs::DYN_REG_COUNT)) {
        connect(r, &QModbusReply::finished, this,
                [=]() { handleReply(r, [](DynReadings &d, float v){ d.torque = v / Scale::DYN_TORQUE; }); });
    } else { --ctx->pending; }

    if (auto *r = sendReadRequest(m_sensorClient, m_sensorSlaveAddr,
                                  Regs::DYN_SPEED_START, Regs::DYN_REG_COUNT)) {
        connect(r, &QModbusReply::finished, this,
                [=]() { handleReply(r, [](DynReadings &d, float v){ d.speed = v / Scale::DYN_SPEED; }); });
    } else { --ctx->pending; }

    if (auto *r = sendReadRequest(m_sensorClient, m_sensorSlaveAddr,
                                  Regs::DYN_POWER_START, Regs::DYN_REG_COUNT)) {
        connect(r, &QModbusReply::finished, this,
                [=]() { handleReply(r, [](DynReadings &d, float v){ d.power = v / Scale::DYN_POWER; }); });
    } else { --ctx->pending; }
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Read current source
// ═══════════════════════════════════════════════════════════════════════════════

void TorqueStand::readCurrentSource()
{
    if (!isCurrentSourceConnected()) {
        emit errorOccurred("CurrentSource", "Current source not connected");
        return;
    }

    auto *reply = sendReadRequest(m_currentSourceClient, m_currentSourceSlaveAddr,
                                  Regs::CS_MEASURED_START, Regs::CS_REG_COUNT);
    if (!reply) return;

    connect(reply, &QModbusReply::finished, this, [this, reply]() {
        if (reply->error() != QModbusDevice::NoError) {
            emit errorOccurred("CurrentSource", reply->errorString());
        } else {
            auto values = reply->result().values();
            if (values.size() >= 2) {
                CurrentSourceReadings d;
                // Big-endian word order: reg[0]=high, reg[1]=low
                quint32 raw = (static_cast<quint32>(values[0]) << 16) | values[1];
                d.measured = static_cast<float>(raw);
                emit currentSourceDataReady(d);
            }
        }
        reply->deleteLater();
    });
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Write current setpoint
// ═══════════════════════════════════════════════════════════════════════════════

void TorqueStand::writeCurrent(float milliamps)
{
    if (!isCurrentSourceConnected()) {
        emit errorOccurred("CurrentSource", "Current source not connected");
        return;
    }
    if (!m_modbusControlActive) {
        return; // источник тока не в режиме ModBus — запись бессмысленна
    }

    // Device expects raw integer 0-8000 across 2 registers (big-endian word order)
    // Full scale: 500 mA = raw 8000. Input clamped to 0–100 mA.
    quint32 raw = static_cast<quint32>(qBound(0.0f, (milliamps / 500.0f) * 8000.0f, 8000.0f));

    QModbusDataUnit unit(QModbusDataUnit::HoldingRegisters,
                         Regs::CS_WRITE_START,
                         2);
    unit.setValue(0, static_cast<quint16>(raw >> 16));    // high word
    unit.setValue(1, static_cast<quint16>(raw & 0xFFFF)); // low word

    auto *reply = m_currentSourceClient->sendWriteRequest(unit, m_currentSourceSlaveAddr);
    if (!reply) {
        emit errorOccurred("CurrentSource", m_currentSourceClient->errorString());
        return;
    }

    if (reply->isFinished()) {
        emit currentWritten(milliamps);
        reply->deleteLater();
    } else {
        connect(reply, &QModbusReply::finished, this, [this, reply, milliamps]() {
            if (reply->error() != QModbusDevice::NoError)
                emit errorOccurred("CurrentSource", reply->errorString());
            else
                emit currentWritten(milliamps);
            reply->deleteLater();
        });
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Switch current source control mode via register 0x06
// ═══════════════════════════════════════════════════════════════════════════════

void TorqueStand::writeControlMode(bool modbusControl)
{
    if (!isCurrentSourceConnected()) {
        emit errorOccurred("CurrentSource", "Current source not connected");
        return;
    }

    m_modbusControlActive = modbusControl;

    QModbusDataUnit unit(QModbusDataUnit::HoldingRegisters,
                         Regs::CS_CONTROL_START,
                         Regs::CS_CONTROL_COUNT);
    unit.setValue(0, 0);                                  // high word всегда 0
    unit.setValue(1, static_cast<quint16>(modbusControl ? 1 : 0)); // low word: 1=ModBus, 0=ручное

    auto *reply = m_currentSourceClient->sendWriteRequest(unit, m_currentSourceSlaveAddr);
    if (!reply) {
        emit errorOccurred("CurrentSource", m_currentSourceClient->errorString());
        return;
    }

    if (reply->isFinished()) {
        reply->deleteLater();
    } else {
        connect(reply, &QModbusReply::finished, this, [this, reply, modbusControl]() {
            if (reply->error() != QModbusDevice::NoError)
                emit errorOccurred("CurrentSource", reply->errorString());
            reply->deleteLater();
        });
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Helpers
// ═══════════════════════════════════════════════════════════════════════════════

QModbusReply *TorqueStand::sendReadRequest(QModbusRtuSerialClient *client,
                                           int slaveAddress,
                                           int startReg,
                                           quint16 count)
{
    QModbusDataUnit unit(QModbusDataUnit::HoldingRegisters, startReg, count);
    auto *reply = client->sendReadRequest(unit, slaveAddress);
    if (!reply) {
        emit errorOccurred("Modbus", client->errorString());
    }
    return reply;
}

float TorqueStand::registersToFloat(quint16 reg0, quint16 reg1)
{
    // Big-endian word order: reg0 = high word, reg1 = low word
    // Data is a 32-bit signed integer, not IEEE 754 float
    qint32 raw = static_cast<qint32>((static_cast<quint32>(reg0) << 16) | reg1);
    return static_cast<float>(raw);
}