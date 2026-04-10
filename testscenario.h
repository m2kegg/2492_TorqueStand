#pragma once
#include <QString>
#include <QVector>

enum class PointDirection {
    CW,
    CCW
};

struct TestPoint {
    int rpm = 0;
    double normCurrent = 0.0; // Ток нагрузки, мА (макс. 100 мА)
    PointDirection direction = PointDirection::CW;
    int pauseBetweenStepsSec = 2;
    int loadDurationSec = 10;
};

struct TestResult {
    int    step;
    int    rpm;
    double torqueNm;    // Nm
    double powerW;      // W
};

struct EngineCurvePoint {
    int rpm = 0;
    double torqueNm = 0.0;
};

struct EngineProfile {
    QString name;
    QVector<EngineCurvePoint> torqueCurve;
};

struct ScenarioConfig {
    QString name;
    QVector<TestPoint> points;
};

struct ConnectionConfig {
    QString arduinoPort;
    int arduinoBaud = 9600;
    QString rs485Port;
    int rs485Baud = 115200;
    int torqueSensorId = 1;
    int currentSourceId = 2;
};

struct HardwareConfig {
    int microstepsPerRev = 1600;
    int maxRpm = 1000;
    double maxTorque = 3.0;
    double torqueOffset = 0.0;
};

QString scenarioStoragePath();
QVector<ScenarioConfig> loadScenarios(QString *error = nullptr);
bool saveScenarios(const QVector<ScenarioConfig> &scenarios, QString *error = nullptr);
QVector<ScenarioConfig> defaultScenarios();

QString engineProfilesStoragePath();
QVector<EngineProfile> loadEngineProfiles(QString *error = nullptr);
bool saveEngineProfiles(const QVector<EngineProfile> &profiles, QString *error = nullptr);
QVector<EngineProfile> defaultEngineProfiles();

QString pointDirectionToString(PointDirection direction);
PointDirection pointDirectionFromString(const QString &value);