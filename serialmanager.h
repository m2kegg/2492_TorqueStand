#pragma once
#include <QObject>
#include <QSerialPort>

// Parsed STATUS response from nemo.ino:
// MODE=MANUAL EN=1 DIR=1 STEPS=200 RPM_MAN=0.0 RPM_SET=150.0 RPM_EFF=150.0 RPM_REAL=149.5 CORR=1.0023 HZ=500
struct ArduinoData {
    bool    enabled      = false;
    bool    programMode  = false;   // false = MANUAL, true = PROGRAM
    bool    dir          = true;    // true = CW (DIR=1), false = CCW (DIR=0)
    quint16 stepsPerRev  = 200;
    float   rpmManual    = 0.0f;   // RPM_MAN — potentiometer target (manual mode)
    float   rpmSet       = 0.0f;   // RPM_SET — commanded target (RPM= command)
    float   rpmEffective = 0.0f;   // RPM_EFF — actual target after correction
    float   rpmReal      = 0.0f;   // RPM_REAL — last REAL_RPM value from host
    float   correction   = 1.0f;   // CORR — closed-loop correction factor
    quint32 freqHz       = 0;      // HZ — step frequency
};

class SerialManager : public QObject
{
    Q_OBJECT
public:
    explicit SerialManager(QObject *parent = nullptr);
    ~SerialManager();

    bool connectArduino(const QString &port, int baud = 9600);
    void disconnectAll();
    bool isArduinoConnected() const;

    // Sends a single KEY=VALUE command line to Arduino (newline appended automatically)
    void sendCommand(const QString &cmd);

signals:
    void arduinoStatusChanged(bool connected);
    void arduinoDataReceived(const ArduinoData &data);
    void arduinoReady();   // Arduino прислала "READY" после загрузки
    void logMessage(const QString &msg);

private slots:
    void onArduinoReadyRead();

private:
    QSerialPort *m_arduino    = nullptr;
    QByteArray   m_arduinoBuf;

    void parseArduinoLine(const QByteArray &line);
};
