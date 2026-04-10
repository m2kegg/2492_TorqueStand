#pragma once

#include <QDialog>
#include <QVector>

#include "testscenario.h"

class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;
class QTableWidget;
class QLabel;
class QTimer;
class TorqueStand;
struct DynReadings;

class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SettingsDialog(QWidget *parent = nullptr);
    ~SettingsDialog() override;

    void setData(const QVector<ScenarioConfig> &scenarios,
                 int selectedScenario,
                 const QVector<EngineProfile> &engineProfiles,
                 int selectedEngine,
                 const ConnectionConfig &connection,
                 const HardwareConfig &hardware,
                 double currentTorque);

    void startCalibrationPolling(TorqueStand *stand);

    QVector<ScenarioConfig> scenarios() const;
    int selectedScenarioIndex() const;
    QVector<EngineProfile> engineProfiles() const;
    int selectedEngineIndex() const;
    ConnectionConfig connectionConfig() const;
    HardwareConfig hardwareConfig() const;
    bool zeroRequested() const;

private slots:
    void onScenarioChanged(int index);
    void onCreateScenario();
    void onAddPoint();
    void onDeleteSelectedPoint();
    void onSaveAs();
    void onDeleteScenario();
    void onSetZero();
    void onEngineChanged(int index);
    void onCreateEngine();
    void onAddCurvePoint();
    void onDeleteCurvePoint();
    void onCalibTimerTick();
    void onSensorDataForCalib(const DynReadings &data);
    void accept() override;

private:
    QVector<ScenarioConfig> m_scenarios;
    int m_selectedScenarioIndex = 0;
    QVector<EngineProfile> m_engineProfiles;
    int m_selectedEngineIndex = 0;
    ConnectionConfig m_connection;
    HardwareConfig m_hardware;
    bool m_zeroRequested = false;

    TorqueStand *m_torqueStand = nullptr;
    QTimer      *m_calibTimer  = nullptr;

    QComboBox *m_scenarioSelector = nullptr;
    QTableWidget *m_pointsTable = nullptr;
    QComboBox *m_engineSelector = nullptr;
    QTableWidget *m_curveTable = nullptr;

    QLineEdit *m_arduinoPortEdit = nullptr;
    QSpinBox *m_arduinoBaudSpin = nullptr;
    QLineEdit *m_rs485PortEdit = nullptr;
    QSpinBox *m_rs485BaudSpin = nullptr;
    QSpinBox *m_sensorIdSpin = nullptr;
    QSpinBox *m_currentSourceIdSpin = nullptr;

    QComboBox *m_microstepsCombo = nullptr;
    QSpinBox *m_maxRpmSpin = nullptr;
    QDoubleSpinBox *m_maxTorqueSpin = nullptr;

    QLabel *m_currentTorqueLabel  = nullptr;
    QLabel *m_currentRpmLabel     = nullptr;
    QLabel *m_sensorStatusLabel   = nullptr;
    QLabel *m_lastUpdatedLabel    = nullptr;

    void buildUi();
    void loadScenarioToUi(const ScenarioConfig &scenario);
    ScenarioConfig scenarioFromUi() const;
    void saveCurrentScenarioBack(int scenarioIndex);
    void refreshScenarioCombo();
    void loadEngineToUi(const EngineProfile &profile);
    EngineProfile engineFromUi() const;
    void saveCurrentEngineBack(int engineIndex);
    void refreshEngineCombo();
};
