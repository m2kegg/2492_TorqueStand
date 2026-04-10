#pragma once

#include <QElapsedTimer>
#include <QMainWindow>
#include <QTabWidget>
#include <QTimer>
#include <QVector>

#include <QtCharts/QChartView>
#include <QtCharts/QLineSeries>
#include <QtCharts/QValueAxis>

#include "serialmanager.h"
#include "testscenario.h"
#include "TorqueStand.h"

struct ChartSnapshot {
    QString          label;
    QVector<QPointF> torque;      // (время, Nm)
    QVector<QPointF> rpm;         // (время, RPM)
    QVector<QPointF> power;       // (время, W)
    QVector<QPointF> torqueVsRpm; // (RPM, Nm)
    QVector<TestResult> results;
};

QT_BEGIN_NAMESPACE
class QComboBox;
class QLabel;
class QDoubleSpinBox;
class QRadioButton;
class QTableWidget;
class QTextEdit;
class QPushButton;
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void onOpenSettings();
    void onExportReport();
    void onStartTest();
    void onStopTest();
    void onModeChanged();
    void onApplyPcControl();
    void onArduinoData(const ArduinoData &data);
    void onLogMessage(const QString &msg);
    void onTimerTick();
    void onSensorData(const DynReadings &data);
    void onCurrentSourceData(const CurrentSourceReadings &data);
    void onTorqueStandError(const QString &device, const QString &message);
    void onPollModbus();

private:
    enum class ExecutionState {
        Idle,
        RunningStep,
        PauseBetweenSteps
    };

    Ui::MainWindow *ui;
    SerialManager *m_serial;
    TorqueStand *m_torqueStand;
    QTimer *m_timer;
    QTimer *m_modbusPollTimer;

    QTabWidget *m_chartTabs = nullptr;
    QChartView *m_torqueChartView = nullptr;
    QChartView *m_rpmChartView = nullptr;
    QChartView *m_powerChartView = nullptr;
    QChartView *m_torqueVsRpmChartView = nullptr;
    QLineSeries *m_torqueSeries = nullptr;
    QLineSeries *m_rpmSeries = nullptr;
    QLineSeries *m_powerSeries = nullptr;
    QLineSeries *m_torqueVsRpmSeries = nullptr;
    QLineSeries *m_referenceTorqueVsRpmSeries = nullptr;
    QValueAxis *m_torqueAxisX = nullptr;
    QValueAxis *m_torqueAxisY = nullptr;
    QValueAxis *m_rpmAxisX = nullptr;
    QValueAxis *m_rpmAxisY = nullptr;
    QValueAxis *m_powerAxisX = nullptr;
    QValueAxis *m_powerAxisY = nullptr;
    QValueAxis *m_torqueVsRpmAxisX = nullptr;
    QValueAxis *m_torqueVsRpmAxisY = nullptr;

    QLabel *m_arduinoStatus = nullptr;
    QLabel *m_sensorStatus = nullptr;
    QLabel *m_currentSrcStatus = nullptr;
    QLabel *m_torqueValue = nullptr;
    QLabel *m_rpmValue = nullptr;
    QLabel *m_powerValue = nullptr;
    QLabel *m_finalStatus = nullptr;

    QRadioButton *m_autoMode = nullptr;
    QRadioButton *m_pcMode = nullptr;
    QRadioButton *m_manualMode = nullptr;

    QWidget *m_pcControlBlock = nullptr;
    QDoubleSpinBox *m_pcRpmSpin = nullptr;
    QDoubleSpinBox *m_pcCurrentSpin = nullptr;
    QPushButton *m_pcDirectionButton = nullptr;
    QPushButton *m_pcPowerButton = nullptr;
    QPushButton *m_pcApplyButton = nullptr;

    QComboBox *m_chartSelector = nullptr;
    QComboBox *m_scenarioBox = nullptr;
    QTableWidget *m_resultsTable = nullptr;
    QTextEdit *m_scenarioSummary = nullptr;
    QTextEdit *m_console = nullptr;

    QVector<double> m_torqueData;
    QVector<double> m_rpmData;
    QVector<double> m_powerData;
    QVector<double> m_timeAxis;
    QVector<QPointF> m_torqueVsRpmData;
    QVector<TestResult> m_results;

    QVector<ChartSnapshot> m_testSnapshots;
    bool m_viewingSnapshot = false;

    QVector<ScenarioConfig> m_scenarios;
    int m_selectedScenario = 0;
    QVector<EngineProfile> m_engineProfiles;
    int m_selectedEngine = 0;
    ConnectionConfig m_connection;
    HardwareConfig m_hardware;

    enum class ControlMode {
        Automatic,
        PcControl,
        Manual
    };
    ControlMode m_controlMode = ControlMode::Automatic;

    int m_currentStep = -1;
    int m_sampleIndex = 0;
    int m_stepElapsedMs = 0;
    double m_currentPeakTorque = 0.0;
    int m_pauseMsRemaining = 0;

    double m_lastTorque = 0.0;
    int m_lastRpm = 0;
    double m_lastPowerW = 0.0;
    int    m_lastArduinoRpm      = 0;   // RPM_EFF from Arduino STATUS, sensor fallback
    int    m_arduinoTickCount    = 0;   // общий счётчик тиков для Arduino-команд
    double m_rpmFeedbackSum      = 0.0; // накопитель для усреднения RPM перед отправкой
    int    m_rpmFeedbackSamples  = 0;   // кол-во накопленных сэмплов

    // Аккумуляторы для усреднения момента/RPM в пределах одного шага
    double m_stepTorqueSum    = 0.0;
    double m_stepRpmSum       = 0.0;
    int    m_stepSampleCount  = 0;

    ExecutionState m_executionState = ExecutionState::Idle;
    bool m_testRunning = false;
    QElapsedTimer m_lastDataTimer;
    QElapsedTimer m_chartElapsedTimer;
    bool m_liveChartActive = false;
    static constexpr double kLiveWindowSec = 60.0;

    void setupUI();
    void setupChart();
    void sendArduinoInit();

    ScenarioConfig currentScenario() const;
    EngineProfile currentEngineProfile() const;
    int currentDirectionSign(const TestPoint &point) const;
    void setControlMode(ControlMode mode);
    void updateModeUi();
    void sendPcControlCommand();

    void beginRun();
    void beginStep(int stepIndex);
    void finishStep();
    void finishRun();

    void processTelemetry(double torque, int rpm, double powerW);
    void updateTelemetryWidgets(double torque, int rpm, double powerW);
    void updateChart();
    void pruneOldChartPoints(double cutoffTimeSec);
    void rebuildReferenceTorqueCurve();
    void updateScenarioSummary();
    void updateScenarioCombo();
    void saveChartSnapshot();
    void loadChartSnapshot(int snapshotIndex);
    void addResultRow(const TestResult &r);
    void updateStatus();
    void updateConnectionIndicators();
    void appendConsole(const QString &message);
    void connectConfiguredPorts();
    void connectModbusDevices();
};