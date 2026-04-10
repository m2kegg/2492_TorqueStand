#include "serialmanager.h"

SerialManager::SerialManager(QObject *parent) : QObject(parent) {}

SerialManager::~SerialManager() { disconnectAll(); }

bool SerialManager::connectArduino(const QString &port, int baud)
{
    if (m_arduino) { m_arduino->close(); delete m_arduino; m_arduino = nullptr; }
    m_arduinoBuf.clear();

    m_arduino = new QSerialPort(this);
    m_arduino->setPortName(port);
    m_arduino->setBaudRate(baud);
    m_arduino->setDataBits(QSerialPort::Data8);
    m_arduino->setParity(QSerialPort::NoParity);
    m_arduino->setStopBits(QSerialPort::OneStop);

    const bool ok = m_arduino->open(QIODevice::ReadWrite);
    if (ok)
        connect(m_arduino, &QSerialPort::readyRead, this, &SerialManager::onArduinoReadyRead);

    emit arduinoStatusChanged(ok);
    return ok;
}

void SerialManager::disconnectAll()
{
    if (m_arduino) {
        m_arduino->close();
        delete m_arduino;
        m_arduino = nullptr;
    }
    m_arduinoBuf.clear();
    emit arduinoStatusChanged(false);
}

bool SerialManager::isArduinoConnected() const
{
    return m_arduino && m_arduino->isOpen();
}

void SerialManager::sendCommand(const QString &cmd)
{
    if (m_arduino && m_arduino->isOpen())
        m_arduino->write((cmd + QStringLiteral("\n")).toUtf8());
}

void SerialManager::onArduinoReadyRead()
{
    if (!m_arduino) return;
    m_arduinoBuf += m_arduino->readAll();

    while (true) {
        const int nl = m_arduinoBuf.indexOf('\n');
        if (nl < 0) break;
        QByteArray line = m_arduinoBuf.left(nl).trimmed();
        m_arduinoBuf = m_arduinoBuf.mid(nl + 1);
        if (!line.isEmpty())
            parseArduinoLine(line);
    }
}

// STATUS response from nemo.ino (sent in response to "STATUS" command):
//   MODE=MANUAL EN=1 DIR=1 STEPS=200 RPM_MAN=0.0 RPM_SET=150.0 RPM_EFF=150.0 RPM_REAL=149.5 CORR=1.0023 HZ=500
//
// Other lines:
//   READY MODE=MANUAL      — startup greeting
//   OK MODE=MANUAL         — mode change confirmation
//   OK EN=1                — enable confirmation
//   OK DIR=0               — direction confirmation
//   OK RPM=150.0           — RPM setpoint confirmation
//   OK REAL_RPM=149.5      — REAL_RPM acknowledged
//   OK CORR=1.0023         — correction factor updated
//   OK STEPS=1600          — steps/rev confirmation
//   ERR: ...               — error message
void SerialManager::parseArduinoLine(const QByteArray &line)
{
    // Startup greeting — Arduino just booted and is ready for commands
    if (line.startsWith("READY")) {
        emit logMessage(QString::fromUtf8(line));
        emit arduinoReady();
        return;
    }

    // STATUS line is identified by the presence of "RPM_EFF=" token
    if (!line.contains("RPM_EFF=")) {
        emit logMessage(QString::fromUtf8(line));
        return;
    }

    ArduinoData data;
    for (const QByteArray &token : line.split(' ')) {
        const int eq = token.indexOf('=');
        if (eq < 0) continue;
        const QByteArray key = token.left(eq).trimmed();
        const QByteArray val = token.mid(eq + 1).trimmed();

        if      (key == "MODE")     data.programMode  = (val == "PROGRAM");
        else if (key == "EN")       data.enabled      = (val.toInt() != 0);
        else if (key == "DIR")      data.dir          = (val.toInt() != 0);
        else if (key == "STEPS")    data.stepsPerRev  = static_cast<quint16>(val.toUInt());
        else if (key == "RPM_MAN")  data.rpmManual    = val.toFloat();
        else if (key == "RPM_SET")  data.rpmSet       = val.toFloat();
        else if (key == "RPM_EFF")  data.rpmEffective = val.toFloat();
        else if (key == "RPM_REAL") data.rpmReal      = val.toFloat();
        else if (key == "CORR")     data.correction   = val.toFloat();
        else if (key == "HZ")       data.freqHz       = val.toUInt();
    }

    emit arduinoDataReceived(data);
}
