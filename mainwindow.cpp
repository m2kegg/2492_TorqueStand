#include "mainwindow.h"

#include <algorithm>

#include "settingsdialog.h"
#include "ui_mainwindow.h"

#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QTableWidget>
#include <QTabWidget>
#include <QPen>
#include <QTextEdit>
#include <QTextStream>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_serial(new SerialManager(this))
    , m_torqueStand(new TorqueStand(this))
    , m_timer(new QTimer(this))
    , m_modbusPollTimer(new QTimer(this))
{
    ui->setupUi(this);

    m_scenarios = loadScenarios();
    if (m_scenarios.isEmpty()) {
        m_scenarios = defaultScenarios();
    }
    m_engineProfiles = loadEngineProfiles();
    if (m_engineProfiles.isEmpty()) {
        m_engineProfiles = defaultEngineProfiles();
    }

    setupUI();

    connect(m_serial, &SerialManager::arduinoDataReceived, this, &MainWindow::onArduinoData);
    connect(m_serial, &SerialManager::logMessage, this, &MainWindow::onLogMessage);
    connect(m_serial, &SerialManager::arduinoStatusChanged, this, [this](bool) { updateConnectionIndicators(); });
    connect(m_timer, &QTimer::timeout, this, &MainWindow::onTimerTick);

    connect(m_torqueStand, &TorqueStand::sensorDataReady, this, &MainWindow::onSensorData);
    connect(m_torqueStand, &TorqueStand::currentSourceDataReady, this, &MainWindow::onCurrentSourceData);
    connect(m_torqueStand, &TorqueStand::errorOccurred, this, &MainWindow::onTorqueStandError);
    connect(m_modbusPollTimer, &QTimer::timeout, this, &MainWindow::onPollModbus);
    m_modbusPollTimer->setInterval(250);

    setWindowTitle(QStringLiteral("АРМ тестирования шагового двигателя v1.0"));
    resize(1280, 780);
    m_timer->setInterval(200);

    updateScenarioCombo();
    updateScenarioSummary();
    updateConnectionIndicators();
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::setupUI()
{
    QWidget *central = new QWidget(this);
    setCentralWidget(central);
    auto *root = new QVBoxLayout(central);

    auto *headerLayout = new QHBoxLayout();
    auto *title = new QLabel(QStringLiteral("<b>АРМ Тестирования ШД</b>"), central);
    title->setStyleSheet("font-size: 18px;");
    headerLayout->addWidget(title);
    headerLayout->addStretch();

    m_arduinoStatus = new QLabel(QStringLiteral("Arduino: OFF"), central);
    m_sensorStatus = new QLabel(QStringLiteral("Датчик: OFF"), central);
    m_currentSrcStatus = new QLabel(QStringLiteral("Ист.тока: OFF"), central);
    for (QLabel *indicator : {m_arduinoStatus, m_sensorStatus, m_currentSrcStatus}) {
        indicator->setStyleSheet("padding: 4px 10px; border: 1px solid #666; border-radius: 10px;");
        headerLayout->addWidget(indicator);
    }

    auto *settingsBtn = new QPushButton(QStringLiteral("Настройки"), central);
    settingsBtn->setStyleSheet("padding: 6px 12px;");
    headerLayout->addWidget(settingsBtn);
    root->addLayout(headerLayout);

    auto *mainLayout = new QHBoxLayout();
    root->addLayout(mainLayout, 1);

    auto *leftPanel = new QGroupBox(QStringLiteral("Панель управления"), central);
    leftPanel->setFixedWidth(340);
    auto *leftLayout = new QVBoxLayout(leftPanel);

    auto *modeLabel = new QLabel(QStringLiteral("Режим:"), leftPanel);
    m_autoMode = new QRadioButton(QStringLiteral("Автоматический"), leftPanel);
    m_pcMode = new QRadioButton(QStringLiteral("Управление с ПК"), leftPanel);
    m_manualMode = new QRadioButton(QStringLiteral("Ручное управление"), leftPanel);
    m_autoMode->setChecked(true);
    leftLayout->addWidget(modeLabel);
    leftLayout->addWidget(m_autoMode);
    leftLayout->addWidget(m_pcMode);
    leftLayout->addWidget(m_manualMode);

    m_pcControlBlock = new QWidget(leftPanel);
    auto *pcBlockLayout = new QVBoxLayout(m_pcControlBlock);
    pcBlockLayout->setContentsMargins(0, 0, 0, 0);
    pcBlockLayout->addWidget(new QLabel(QStringLiteral("Управление с ПК:"), m_pcControlBlock));

    auto *rpmRow = new QHBoxLayout();
    rpmRow->addWidget(new QLabel(QStringLiteral("RPM:"), m_pcControlBlock));
    m_pcRpmSpin = new QDoubleSpinBox(m_pcControlBlock);
    m_pcRpmSpin->setRange(0, 10000);
    m_pcRpmSpin->setDecimals(0);
    m_pcRpmSpin->setSingleStep(10);
    m_pcRpmSpin->setValue(300);
    rpmRow->addWidget(m_pcRpmSpin);
    pcBlockLayout->addLayout(rpmRow);

    auto *currentRow = new QHBoxLayout();
    currentRow->addWidget(new QLabel(QStringLiteral("Ток, мА:"), m_pcControlBlock));
    m_pcCurrentSpin = new QDoubleSpinBox(m_pcControlBlock);
    m_pcCurrentSpin->setRange(0.0, 100.0);
    m_pcCurrentSpin->setDecimals(1);
    m_pcCurrentSpin->setSingleStep(1.0);
    m_pcCurrentSpin->setValue(50.0);
    currentRow->addWidget(m_pcCurrentSpin);
    pcBlockLayout->addLayout(currentRow);

    auto *directionRow = new QHBoxLayout();
    directionRow->addWidget(new QLabel(QStringLiteral("Направление:"), m_pcControlBlock));
    m_pcDirectionButton = new QPushButton(QStringLiteral("CW"), m_pcControlBlock);
    m_pcDirectionButton->setCheckable(true);
    m_pcDirectionButton->setChecked(true);
    directionRow->addWidget(m_pcDirectionButton);
    pcBlockLayout->addLayout(directionRow);

    auto *powerRow = new QHBoxLayout();
    powerRow->addWidget(new QLabel(QStringLiteral("Состояние:"), m_pcControlBlock));
    m_pcPowerButton = new QPushButton(QStringLiteral("Включено"), m_pcControlBlock);
    m_pcPowerButton->setCheckable(true);
    m_pcPowerButton->setChecked(true);
    powerRow->addWidget(m_pcPowerButton);
    pcBlockLayout->addLayout(powerRow);

    m_pcApplyButton = new QPushButton(QStringLiteral("Применить значения"), m_pcControlBlock);
    pcBlockLayout->addWidget(m_pcApplyButton);
    leftLayout->addWidget(m_pcControlBlock);

    leftLayout->addWidget(new QLabel(QStringLiteral("Выбор сценария:"), leftPanel));
    m_scenarioBox = new QComboBox(leftPanel);
    leftLayout->addWidget(m_scenarioBox);

    leftLayout->addWidget(new QLabel(QStringLiteral("Сводка сценария:"), leftPanel));
    m_scenarioSummary = new QTextEdit(leftPanel);
    m_scenarioSummary->setReadOnly(true);
    m_scenarioSummary->setFixedHeight(170);
    leftLayout->addWidget(m_scenarioSummary);

    auto *startBtn = new QPushButton(QStringLiteral("ЗАПУСК ТЕСТА"), leftPanel);
    startBtn->setStyleSheet("background:#2e7d32; color:white; font-weight:bold; padding:10px; font-size:15px;");
    auto *stopBtn = new QPushButton(QStringLiteral("ОСТАНОВИТЬ"), leftPanel);
    stopBtn->setStyleSheet("background:#f9a825; color:black; font-weight:bold; padding:8px;");

    leftLayout->addWidget(startBtn);
    leftLayout->addWidget(stopBtn);

    leftLayout->addWidget(new QLabel(QStringLiteral("Журнал событий:"), leftPanel));
    m_console = new QTextEdit(leftPanel);
    m_console->setReadOnly(true);
    m_console->setStyleSheet("background:#101317; color:#cbf3d2; font-family:Consolas; font-size:12px;");
    leftLayout->addWidget(m_console, 1);

    mainLayout->addWidget(leftPanel);

    auto *rightPanel = new QWidget(central);
    auto *rightLayout = new QVBoxLayout(rightPanel);

    auto *metricsRow = new QHBoxLayout();
    m_torqueValue = new QLabel(QStringLiteral("0.000 Nm\nМомент"), rightPanel);
    m_rpmValue = new QLabel(QStringLiteral("0 RPM\nСкорость"), rightPanel);
    m_powerValue = new QLabel(QStringLiteral("0 W\nМощность"), rightPanel);
    for (QLabel *metric : {m_torqueValue, m_rpmValue, m_powerValue}) {
        metric->setAlignment(Qt::AlignCenter);
        metric->setStyleSheet("border:1px solid #888; border-radius:6px; padding:10px; font-size:20px; font-weight:600; background:#f4f7fb;");
        metricsRow->addWidget(metric);
    }
    rightLayout->addLayout(metricsRow);

    setupChart();

    auto *chartHeaderRow = new QHBoxLayout();
    chartHeaderRow->addWidget(new QLabel(QStringLiteral("График:"), rightPanel));
    m_chartSelector = new QComboBox(rightPanel);
    m_chartSelector->addItem(QStringLiteral("Текущий"));
    chartHeaderRow->addWidget(m_chartSelector, 1);
    rightLayout->addLayout(chartHeaderRow);

    rightLayout->addWidget(m_chartTabs, 1);

    rightLayout->addWidget(new QLabel(QStringLiteral("<b>Таблица результатов</b>"), rightPanel));
    m_resultsTable = new QTableWidget(rightPanel);
    m_resultsTable->setColumnCount(4);
    m_resultsTable->setHorizontalHeaderLabels({
        QStringLiteral("Шаг"),
        QStringLiteral("Обороты"),
        QStringLiteral("Момент"),
        QStringLiteral("Мощность")
    });
    m_resultsTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_resultsTable->verticalHeader()->setVisible(false);
    m_resultsTable->setMinimumHeight(180);
    rightLayout->addWidget(m_resultsTable);

    auto *statusRow = new QHBoxLayout();
    statusRow->addWidget(new QLabel(QStringLiteral("Итоговый статус:"), rightPanel));
    m_finalStatus = new QLabel(QStringLiteral("ОЖИДАНИЕ"), rightPanel);
    m_finalStatus->setAlignment(Qt::AlignCenter);
    m_finalStatus->setStyleSheet("background:#607d8b; color:white; font-size:20px; font-weight:bold; padding:8px 18px; border-radius:6px;");
    auto *exportBtn = new QPushButton(QStringLiteral("Печать/Экспорт отчета"), rightPanel);
    statusRow->addWidget(m_finalStatus);
    statusRow->addStretch();
    statusRow->addWidget(exportBtn);
    rightLayout->addLayout(statusRow);

    mainLayout->addWidget(rightPanel, 1);

    connect(settingsBtn, &QPushButton::clicked, this, &MainWindow::onOpenSettings);
    connect(startBtn, &QPushButton::clicked, this, &MainWindow::onStartTest);
    connect(stopBtn, &QPushButton::clicked, this, &MainWindow::onStopTest);
    connect(exportBtn, &QPushButton::clicked, this, &MainWindow::onExportReport);
    connect(m_autoMode, &QRadioButton::toggled, this, &MainWindow::onModeChanged);
    connect(m_pcMode, &QRadioButton::toggled, this, &MainWindow::onModeChanged);
    connect(m_manualMode, &QRadioButton::toggled, this, &MainWindow::onModeChanged);
    connect(m_pcDirectionButton, &QPushButton::toggled, this, [this](bool checked) {
        m_pcDirectionButton->setText(checked ? QStringLiteral("CW") : QStringLiteral("CCW"));
    });
    connect(m_pcPowerButton, &QPushButton::toggled, this, [this](bool checked) {
        m_pcPowerButton->setText(checked ? QStringLiteral("Включено") : QStringLiteral("Выключено"));
    });
    connect(m_pcApplyButton, &QPushButton::clicked, this, &MainWindow::onApplyPcControl);
    connect(m_scenarioBox, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        m_selectedScenario = qBound(0, index, m_scenarios.size() - 1);
        updateScenarioSummary();
    });
    connect(m_chartSelector, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index <= 0) {
            m_viewingSnapshot = false;
            // Восстанавливаем текущие live-данные в серии
            QVector<QPointF> tPts, rPts, pPts;
            tPts.reserve(m_timeAxis.size());
            rPts.reserve(m_timeAxis.size());
            pPts.reserve(m_timeAxis.size());
            for (int i = 0; i < m_timeAxis.size(); ++i) {
                tPts.append({m_timeAxis[i], m_torqueData[i]});
                rPts.append({m_timeAxis[i], m_rpmData[i]});
                pPts.append({m_timeAxis[i], m_powerData[i]});
            }
            m_torqueSeries->replace(tPts);
            m_rpmSeries->replace(rPts);
            m_powerSeries->replace(pPts);
            m_torqueVsRpmSeries->replace(m_torqueVsRpmData);
            updateChart();
        } else {
            m_viewingSnapshot = true;
            loadChartSnapshot(index - 1);
        }
    });

    updateModeUi();
}

void MainWindow::setupChart()
{
    m_torqueSeries = new QLineSeries(this);
    m_torqueSeries->setName(QStringLiteral("Момент"));

    m_rpmSeries = new QLineSeries(this);
    m_rpmSeries->setName(QStringLiteral("RPM"));

    m_powerSeries = new QLineSeries(this);
    m_powerSeries->setName(QStringLiteral("Мощность"));

    m_torqueVsRpmSeries = new QLineSeries(this);
    m_torqueVsRpmSeries->setName(QStringLiteral("Реальный"));

    m_referenceTorqueVsRpmSeries = new QLineSeries(this);
    m_referenceTorqueVsRpmSeries->setName(QStringLiteral("Эталон"));
    QPen refPen(QColor(QStringLiteral("#6b7280")));
    refPen.setWidth(2);
    refPen.setStyle(Qt::DashLine);
    m_referenceTorqueVsRpmSeries->setPen(refPen);

    m_chartTabs = new QTabWidget(this);

    auto *torqueChart = new QChart();
    torqueChart->addSeries(m_torqueSeries);
    torqueChart->legend()->setVisible(false);
    torqueChart->setTitle(QStringLiteral("Момент (Nm)"));

    m_torqueAxisX = new QValueAxis(this);
    m_torqueAxisX->setTitleText(QStringLiteral("Время (с)"));
    m_torqueAxisX->setRange(0, 100);
    torqueChart->addAxis(m_torqueAxisX, Qt::AlignBottom);
    m_torqueSeries->attachAxis(m_torqueAxisX);

    m_torqueAxisY = new QValueAxis(this);
    m_torqueAxisY->setTitleText(QStringLiteral("Момент (Nm)"));
    m_torqueAxisY->setRange(-0.2, 0.2);
    torqueChart->addAxis(m_torqueAxisY, Qt::AlignLeft);
    m_torqueSeries->attachAxis(m_torqueAxisY);

    m_torqueChartView = new QChartView(torqueChart, this);
    m_torqueChartView->setRenderHint(QPainter::Antialiasing);
    m_torqueChartView->setMinimumHeight(280);

    auto *rpmChart = new QChart();
    rpmChart->addSeries(m_rpmSeries);
    rpmChart->legend()->setVisible(false);
    rpmChart->setTitle(QStringLiteral("Обороты (RPM)"));

    m_rpmAxisX = new QValueAxis(this);
    m_rpmAxisX->setTitleText(QStringLiteral("Время (с)"));
    m_rpmAxisX->setRange(0, 100);
    rpmChart->addAxis(m_rpmAxisX, Qt::AlignBottom);
    m_rpmSeries->attachAxis(m_rpmAxisX);

    m_rpmAxisY = new QValueAxis(this);
    m_rpmAxisY->setTitleText(QStringLiteral("Обороты (RPM)"));
    m_rpmAxisY->setRange(0, 2000);
    rpmChart->addAxis(m_rpmAxisY, Qt::AlignLeft);
    m_rpmSeries->attachAxis(m_rpmAxisY);

    m_rpmChartView = new QChartView(rpmChart, this);
    m_rpmChartView->setRenderHint(QPainter::Antialiasing);
    m_rpmChartView->setMinimumHeight(280);

    auto *powerChart = new QChart();
    powerChart->addSeries(m_powerSeries);
    powerChart->legend()->setVisible(false);
    powerChart->setTitle(QStringLiteral("Мощность (W)"));

    m_powerAxisX = new QValueAxis(this);
    m_powerAxisX->setTitleText(QStringLiteral("Время (с)"));
    m_powerAxisX->setRange(0, 100);
    powerChart->addAxis(m_powerAxisX, Qt::AlignBottom);
    m_powerSeries->attachAxis(m_powerAxisX);

    m_powerAxisY = new QValueAxis(this);
    m_powerAxisY->setTitleText(QStringLiteral("Мощность (W)"));
    m_powerAxisY->setRange(0, 100);
    powerChart->addAxis(m_powerAxisY, Qt::AlignLeft);
    m_powerSeries->attachAxis(m_powerAxisY);

    m_powerChartView = new QChartView(powerChart, this);
    m_powerChartView->setRenderHint(QPainter::Antialiasing);
    m_powerChartView->setMinimumHeight(280);

    auto *torqueVsRpmChart = new QChart();
    torqueVsRpmChart->addSeries(m_torqueVsRpmSeries);
    torqueVsRpmChart->legend()->setVisible(false);
    torqueVsRpmChart->setTitle(QStringLiteral("Зависимость момента от оборотов"));

    m_torqueVsRpmAxisX = new QValueAxis(this);
    m_torqueVsRpmAxisX->setTitleText(QStringLiteral("Обороты (RPM)"));
    m_torqueVsRpmAxisX->setRange(0, 2000);
    torqueVsRpmChart->addAxis(m_torqueVsRpmAxisX, Qt::AlignBottom);
    m_torqueVsRpmSeries->attachAxis(m_torqueVsRpmAxisX);

    m_torqueVsRpmAxisY = new QValueAxis(this);
    m_torqueVsRpmAxisY->setTitleText(QStringLiteral("Момент (Nm)"));
    m_torqueVsRpmAxisY->setRange(-0.2, 0.2);
    torqueVsRpmChart->addAxis(m_torqueVsRpmAxisY, Qt::AlignLeft);
    m_torqueVsRpmSeries->attachAxis(m_torqueVsRpmAxisY);

    m_torqueVsRpmChartView = new QChartView(torqueVsRpmChart, this);
    m_torqueVsRpmChartView->setRenderHint(QPainter::Antialiasing);
    m_torqueVsRpmChartView->setMinimumHeight(280);

    torqueVsRpmChart->addSeries(m_referenceTorqueVsRpmSeries);
    m_referenceTorqueVsRpmSeries->attachAxis(m_torqueVsRpmAxisX);
    m_referenceTorqueVsRpmSeries->attachAxis(m_torqueVsRpmAxisY);
    torqueVsRpmChart->legend()->setVisible(true);

    m_chartTabs->addTab(m_torqueVsRpmChartView, QStringLiteral("Момент(RPM)"));
    m_chartTabs->addTab(m_torqueChartView, QStringLiteral("Момент"));
    m_chartTabs->addTab(m_rpmChartView, QStringLiteral("Обороты"));
    m_chartTabs->addTab(m_powerChartView, QStringLiteral("Мощность"));

    rebuildReferenceTorqueCurve();
}

void MainWindow::setControlMode(ControlMode mode)
{
    if (m_controlMode == mode)
        return;
    m_controlMode = mode;
    updateModeUi();

    // Переключаем источник тока независимо от Arduino
    if (m_torqueStand->isCurrentSourceConnected()) {
        const bool modbusControl = (mode != ControlMode::Manual);
        m_torqueStand->writeControlMode(modbusControl);
    }

    if (!m_serial->isArduinoConnected())
        return;

    if (mode == ControlMode::Manual) {
        m_serial->sendCommand(QStringLiteral("EN=0"));
        m_serial->sendCommand(QStringLiteral("MODE=MANUAL"));
        appendConsole(QStringLiteral("Ручной режим: Arduino переведена в MODE=MANUAL, двигатель остановлен"));
    } else if (mode == ControlMode::PcControl) {
        m_serial->sendCommand(QStringLiteral("MODE=PROGRAM"));
        appendConsole(QStringLiteral("Режим ПК: Arduino переведена в MODE=PROGRAM"));
    } else if (mode == ControlMode::Automatic) {
        m_serial->sendCommand(QStringLiteral("MODE=PROGRAM"));
    }
}

void MainWindow::updateModeUi()
{
    const bool automatic = m_controlMode == ControlMode::Automatic;
    const bool pcControl = m_controlMode == ControlMode::PcControl;
    const bool manual = m_controlMode == ControlMode::Manual;

    if (m_autoMode->isChecked() != automatic) {
        m_autoMode->blockSignals(true);
        m_autoMode->setChecked(automatic);
        m_autoMode->blockSignals(false);
    }
    if (m_pcMode->isChecked() != pcControl) {
        m_pcMode->blockSignals(true);
        m_pcMode->setChecked(pcControl);
        m_pcMode->blockSignals(false);
    }
    if (m_manualMode->isChecked() != manual) {
        m_manualMode->blockSignals(true);
        m_manualMode->setChecked(manual);
        m_manualMode->blockSignals(false);
    }

    m_scenarioBox->setEnabled(automatic);
    m_pcControlBlock->setVisible(pcControl);
    m_scenarioSummary->setVisible(automatic || manual);

    if (automatic) {
        updateScenarioSummary();
    } else if (pcControl) {
        m_scenarioSummary->setText(QStringLiteral("Режим управления с ПК: задайте RPM и ток ниже и нажмите Применить значения."));
    } else {
        m_scenarioSummary->setText(QStringLiteral("Ручной режим: управление не с ПК-блока, а с помощью потенциометров и блоков на комплексе."));
    }
}

void MainWindow::sendPcControlCommand()
{
    if (!m_serial->isArduinoConnected()) {
        QMessageBox::warning(this,
                             QStringLiteral("Управление с ПК"),
                             QStringLiteral("Arduino не подключена."));
        return;
    }

    const int rpm = qBound(0, static_cast<int>(m_pcRpmSpin->value()), m_hardware.maxRpm);
    const double current = m_pcCurrentSpin->value();
    const bool isCW = m_pcDirectionButton->isChecked();
    const bool isOn = m_pcPowerButton->isChecked();

    m_serial->sendCommand(QStringLiteral("MODE=PROGRAM"));
    m_serial->sendCommand(QStringLiteral("DIR=%1").arg(isCW ? 1 : 0));
    m_serial->sendCommand(QStringLiteral("RPM=%1").arg(rpm));
    m_serial->sendCommand(QStringLiteral("EN=%1").arg(isOn ? 1 : 0));

    const QString dirStr = isCW ? QStringLiteral("CW") : QStringLiteral("CCW");
    appendConsole(QStringLiteral("ПК-управление: RPM=%1, ток=%2 мА, направление=%3, состояние=%4")
                      .arg(rpm)
                      .arg(current, 0, 'f', 1)
                      .arg(dirStr)
                      .arg(isOn ? QStringLiteral("Включено") : QStringLiteral("Выключено")));

    if (m_torqueStand->isCurrentSourceConnected()) {
        const float milliamps = isOn ? static_cast<float>(current) : 0.0f;
        m_torqueStand->writeCurrent(milliamps);
    }
}

ScenarioConfig MainWindow::currentScenario() const
{
    if (m_scenarios.isEmpty()) {
        return ScenarioConfig();
    }
    const int idx = qBound(0, m_selectedScenario, m_scenarios.size() - 1);
    return m_scenarios.at(idx);
}

EngineProfile MainWindow::currentEngineProfile() const
{
    if (m_engineProfiles.isEmpty()) {
        return EngineProfile();
    }
    const int idx = qBound(0, m_selectedEngine, m_engineProfiles.size() - 1);
    return m_engineProfiles.at(idx);
}

int MainWindow::currentDirectionSign(const TestPoint &point) const
{
    if (point.direction == PointDirection::CW) {
        return 1;
    }
    if (point.direction == PointDirection::CCW) {
        return -1;
    }
    return 1;
}

void MainWindow::beginRun()
{
    setControlMode(ControlMode::Automatic);
    // setControlMode пропускает тело при отсутствии смены режима —
    // принудительно переводим источник тока в ModBus-режим
    if (m_torqueStand->isCurrentSourceConnected())
        m_torqueStand->writeControlMode(true);

    m_results.clear();
    m_resultsTable->setRowCount(0);
    m_torqueData.clear();
    m_rpmData.clear();
    m_powerData.clear();
    m_timeAxis.clear();
    m_torqueVsRpmData.clear();
    m_torqueSeries->clear();
    m_rpmSeries->clear();
    m_powerSeries->clear();
    m_torqueVsRpmSeries->clear();
    // При старте теста — всегда смотрим live
    m_viewingSnapshot = false;
    m_chartSelector->blockSignals(true);
    m_chartSelector->setCurrentIndex(0);
    m_chartSelector->setEnabled(false);
    m_chartSelector->blockSignals(false);

    m_sampleIndex        = 0;
    m_stepElapsedMs      = 0;
    m_arduinoTickCount   = 0;
    m_rpmFeedbackSum     = 0.0;
    m_rpmFeedbackSamples = 0;
    m_currentStep        = 0;
    m_currentPeakTorque = 0.0;
    m_executionState = ExecutionState::RunningStep;
    m_testRunning = true;
    m_liveChartActive = false; // restart chart timer for this test

    m_finalStatus->setText(QStringLiteral("В ПРОЦЕССЕ"));
    m_finalStatus->setStyleSheet("background:#1565c0; color:white; font-size:20px; font-weight:bold; padding:8px 18px; border-radius:6px;");

    beginStep(m_currentStep);
    m_timer->start();
    if (m_torqueStand->isSensorConnected()) {
        m_modbusPollTimer->start();
    }
}

void MainWindow::beginStep(int stepIndex)
{
    const ScenarioConfig scenario = currentScenario();
    if (stepIndex < 0 || stepIndex >= scenario.points.size()) {
        finishRun();
        return;
    }

    m_currentStep        = stepIndex;
    m_stepElapsedMs      = 0;
    m_currentPeakTorque  = 0.0;
    m_stepTorqueSum      = 0.0;
    m_stepRpmSum         = 0.0;
    m_stepSampleCount    = 0;
    m_rpmFeedbackSum     = 0.0;
    m_rpmFeedbackSamples = 0;

    const TestPoint point = scenario.points.at(stepIndex);
    const QString direction = currentDirectionSign(point) > 0 ? QStringLiteral("CW") : QStringLiteral("CCW");
    appendConsole(QStringLiteral("Старт шага %1: %2 RPM, направление %3")
                      .arg(stepIndex + 1)
                      .arg(point.rpm)
                      .arg(direction));

    if (m_serial->isArduinoConnected()) {
        const int dirVal = (point.direction == PointDirection::CW) ? 1 : 0;
        const int clampedRpm = qBound(0, point.rpm, m_hardware.maxRpm);
        m_serial->sendCommand(QStringLiteral("MODE=PROGRAM"));
        m_serial->sendCommand(QStringLiteral("DIR=%1").arg(dirVal));
        m_serial->sendCommand(QStringLiteral("RPM=%1").arg(clampedRpm));
        m_serial->sendCommand(QStringLiteral("EN=1"));
    }

    if (m_torqueStand->isCurrentSourceConnected()) {
        m_torqueStand->writeCurrent(static_cast<float>(point.normCurrent));
    }
}

void MainWindow::finishStep()
{
    const ScenarioConfig scenario = currentScenario();
    if (m_currentStep < 0 || m_currentStep >= scenario.points.size()) {
        return;
    }
    const TestPoint point = scenario.points.at(m_currentStep);

    TestResult result;
    result.step = m_results.size() + 1;
    result.rpm = m_lastRpm;
    result.torqueNm = m_lastTorque;
    result.powerW = m_lastPowerW;
    m_results.append(result);
    addResultRow(result);

    appendConsole(QStringLiteral("Шаг %1 завершен: RPM=%2, M=%3 Nm, P=%4 W")
                      .arg(result.step)
                      .arg(result.rpm)
                      .arg(result.torqueNm, 0, 'f', 3)
                      .arg(result.powerW, 0, 'f', 1));

    // Одна усреднённая точка (RPM, момент) на шаг для характеристической кривой
    if (m_stepSampleCount > 0) {
        const QPointF pt(m_stepRpmSum / m_stepSampleCount,
                         m_stepTorqueSum / m_stepSampleCount);
        m_torqueVsRpmData.append(pt);
        if (!m_viewingSnapshot) {
            // Перестраиваем серию отсортированной — порядок шагов может быть любым
            QVector<QPointF> sorted = m_torqueVsRpmData;
            std::sort(sorted.begin(), sorted.end(),
                      [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
            m_torqueVsRpmSeries->replace(sorted);
        }
    }

    m_executionState = ExecutionState::PauseBetweenSteps;
    m_pauseMsRemaining = qMax(0, point.pauseBetweenStepsSec) * 1000;
}

void MainWindow::finishRun()
{
    m_timer->stop();
    m_modbusPollTimer->stop();
    m_testRunning = false;
    m_executionState = ExecutionState::Idle;
    updateStatus();

    if (m_serial->isArduinoConnected()) {
        m_serial->sendCommand(QStringLiteral("EN=0"));
        m_serial->sendCommand(QStringLiteral("MODE=MANUAL"));
    }
    if (m_torqueStand->isCurrentSourceConnected()) {
        m_torqueStand->writeCurrent(0.0f);
        m_torqueStand->writeControlMode(false); // источник тока → ручное управление
    }

    saveChartSnapshot();
}

void MainWindow::saveChartSnapshot()
{
    if (m_torqueData.isEmpty())
        return;

    ChartSnapshot snap;
    const ScenarioConfig sc = currentScenario();
    snap.label = QStringLiteral("Тест %1 — %2 — %3")
                     .arg(m_testSnapshots.size() + 1)
                     .arg(sc.name)
                     .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")));

    snap.torque.reserve(m_timeAxis.size());
    snap.rpm.reserve(m_timeAxis.size());
    snap.power.reserve(m_timeAxis.size());
    for (int i = 0; i < m_timeAxis.size(); ++i) {
        snap.torque.append({m_timeAxis[i], m_torqueData[i]});
        snap.rpm.append({m_timeAxis[i], m_rpmData[i]});
        snap.power.append({m_timeAxis[i], m_powerData[i]});
    }
    // Сортируем по RPM — корректная кривая при любом порядке шагов
    QVector<QPointF> sortedTvR = m_torqueVsRpmData;
    std::sort(sortedTvR.begin(), sortedTvR.end(),
              [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
    snap.torqueVsRpm = sortedTvR;
    snap.results     = m_results;

    m_testSnapshots.append(snap);

    m_chartSelector->blockSignals(true);
    m_chartSelector->addItem(snap.label);
    // Переключаемся на только что завершённый тест
    m_chartSelector->setCurrentIndex(m_chartSelector->count() - 1);
    m_chartSelector->setEnabled(true);
    m_chartSelector->blockSignals(false);

    // Загружаем снапшот в серии (тест только что закончился — показываем его)
    loadChartSnapshot(m_testSnapshots.size() - 1);
    m_viewingSnapshot = true;
}

void MainWindow::loadChartSnapshot(int snapshotIndex)
{
    if (snapshotIndex < 0 || snapshotIndex >= m_testSnapshots.size())
        return;

    const ChartSnapshot &snap = m_testSnapshots.at(snapshotIndex);
    m_torqueSeries->replace(snap.torque);
    m_rpmSeries->replace(snap.rpm);
    m_powerSeries->replace(snap.power);
    m_torqueVsRpmSeries->replace(snap.torqueVsRpm);
    updateChart();
}

void MainWindow::processTelemetry(double torque, int rpm, double powerW)
{
    const double calibratedTorque = torque - m_hardware.torqueOffset;
    m_lastTorque = calibratedTorque;
    const int rpmAbs = qAbs(rpm);
    m_lastRpm = rpmAbs;
    m_lastPowerW = powerW;
    updateTelemetryWidgets(calibratedTorque, rpmAbs, powerW);

    // Start chart timer on very first data point (or after test reset)
    if (!m_liveChartActive) {
        m_chartElapsedTimer.start();
        m_liveChartActive = true;
    }
    const double timeSec = m_chartElapsedTimer.elapsed() / 1000.0;

    // Всегда пишем в буферы
    m_torqueData.append(calibratedTorque);
    m_rpmData.append(static_cast<double>(rpmAbs));
    m_powerData.append(powerW);
    m_timeAxis.append(timeSec);
    // В серии — только если не смотрим снапшот
    if (!m_viewingSnapshot) {
        m_torqueSeries->append(timeSec, calibratedTorque);
        m_rpmSeries->append(timeSec, rpmAbs);
        m_powerSeries->append(timeSec, powerW);
    }

    if (m_testRunning && m_executionState == ExecutionState::RunningStep) {
        // Test-specific: build torque-vs-RPM curve and run safety checks
        const ScenarioConfig scenario = currentScenario();
        if (m_currentStep >= 0 && m_currentStep < scenario.points.size()) {
            const TestPoint &point = scenario.points.at(m_currentStep);
            m_currentPeakTorque = qMax(m_currentPeakTorque, calibratedTorque);
            // Накапливаем для усреднения — точка добавится в finishStep
            m_stepTorqueSum   += calibratedTorque;
            m_stepRpmSum      += rpmAbs;
            ++m_stepSampleCount;

            const bool overload = calibratedTorque > m_hardware.maxTorque;
            // Grace-период 3 с: не реагируем на низкий RPM пока мотор не разогнался
            const bool rpmDrop = point.rpm > 0
                                 && m_stepElapsedMs > 3000
                                 && rpmAbs < qAbs(point.rpm) * 0.2;
            if (overload) {
                appendConsole(QStringLiteral("Перегрузка: момент %1 Nm выше лимита %2 Nm. Выполнена остановка теста.")
                                  .arg(calibratedTorque, 0, 'f', 3)
                                  .arg(m_hardware.maxTorque, 0, 'f', 2));
                onStopTest();
                return;
            }
            if (rpmDrop) {
                finishStep();
            }
        }
    } else if (!m_testRunning) {
        // Live monitoring: trim data older than the rolling window
        const double cutoff = timeSec - kLiveWindowSec;
        if (cutoff > 0.0) {
            pruneOldChartPoints(cutoff);
        }
    }

    updateChart();
}

void MainWindow::updateTelemetryWidgets(double torque, int rpm, double powerW)
{
    m_torqueValue->setText(QStringLiteral("%1 Nm\nМомент").arg(torque, 0, 'f', 3));
    m_rpmValue->setText(QStringLiteral("%1 RPM\nСкорость").arg(qAbs(rpm)));
    m_powerValue->setText(QStringLiteral("%1 W\nМощность").arg(powerW, 0, 'f', 1));
}

void MainWindow::updateChart()
{
    // Выбираем источник данных для расчёта диапазонов осей
    const QVector<QPointF> *torquePts = nullptr;
    const QVector<QPointF> *rpmPts    = nullptr;
    const QVector<QPointF> *powerPts  = nullptr;

    QVector<QPointF> liveTorque, liveRpm, livePower;

    if (m_viewingSnapshot) {
        const int idx = m_chartSelector->currentIndex() - 1;
        if (idx < 0 || idx >= m_testSnapshots.size())
            return;
        const ChartSnapshot &snap = m_testSnapshots.at(idx);
        if (snap.torque.isEmpty())
            return;
        torquePts = &snap.torque;
        rpmPts    = &snap.rpm;
        powerPts  = &snap.power;
    } else {
        if (m_timeAxis.isEmpty())
            return;
        liveTorque.reserve(m_timeAxis.size());
        liveRpm.reserve(m_timeAxis.size());
        livePower.reserve(m_timeAxis.size());
        for (int i = 0; i < m_timeAxis.size(); ++i) {
            liveTorque.append({m_timeAxis[i], m_torqueData[i]});
            liveRpm.append({m_timeAxis[i], m_rpmData[i]});
            livePower.append({m_timeAxis[i], m_powerData[i]});
        }
        torquePts = &liveTorque;
        rpmPts    = &liveRpm;
        powerPts  = &livePower;
    }

    const double minTime = torquePts->first().x();
    const double maxTime = torquePts->last().x();
    double xMin, xMax;
    if (m_testRunning && !m_viewingSnapshot) {
        xMin = minTime;
        xMax = qMax(minTime + 10.0, maxTime + 2.0);
    } else if (m_viewingSnapshot) {
        xMin = minTime;
        xMax = maxTime + 2.0;
    } else {
        xMin = qMax(0.0, maxTime - kLiveWindowSec);
        xMax = maxTime + 2.0;
    }
    m_torqueAxisX->setRange(xMin, xMax);
    m_rpmAxisX->setRange(xMin, xMax);
    m_powerAxisX->setRange(xMin, xMax);

    double minTorque = 0.0, maxTorque = 0.0;
    for (const QPointF &p : *torquePts) {
        minTorque = qMin(minTorque, p.y());
        maxTorque = qMax(maxTorque, p.y());
    }
    for (const QPointF &p : m_referenceTorqueVsRpmSeries->points()) {
        minTorque = qMin(minTorque, p.y());
        maxTorque = qMax(maxTorque, p.y());
    }
    const double span = maxTorque - minTorque;
    const double margin = qMax(0.01, span * 0.2);
    double lower = minTorque - margin;
    double upper = maxTorque + margin;
    if (span < 0.02) { lower = qMin(lower, -0.1); upper = qMax(upper, 0.1); }
    m_torqueAxisY->setRange(lower, upper);
    m_torqueVsRpmAxisY->setRange(lower, upper);

    double maxPower = 0.0;
    for (const QPointF &p : *powerPts)
        maxPower = qMax(maxPower, qAbs(p.y()));
    m_powerAxisY->setRange(0.0, qMax(50.0, maxPower * 1.2 + 10.0));

    double maxRpm = 0.0;
    for (const QPointF &p : *rpmPts)
        maxRpm = qMax(maxRpm, qAbs(p.y()));
    for (const QPointF &p : m_referenceTorqueVsRpmSeries->points())
        maxRpm = qMax(maxRpm, qAbs(p.x()));
    const double rpmUpper = qMax(200.0, maxRpm * 1.1 + 50.0);
    m_rpmAxisY->setRange(0.0, rpmUpper);
    m_torqueVsRpmAxisX->setRange(0.0, rpmUpper);
}

void MainWindow::pruneOldChartPoints(double cutoffTimeSec)
{
    int count = 0;
    while (count < m_timeAxis.size() && m_timeAxis.at(count) < cutoffTimeSec) {
        ++count;
    }
    if (count == 0) {
        return;
    }
    m_timeAxis.remove(0, count);
    m_torqueData.remove(0, count);
    m_rpmData.remove(0, count);
    m_powerData.remove(0, count);
    m_torqueSeries->removePoints(0, count);
    m_rpmSeries->removePoints(0, count);
    m_powerSeries->removePoints(0, count);
}

void MainWindow::rebuildReferenceTorqueCurve()
{
    m_referenceTorqueVsRpmSeries->clear();
    if (m_engineProfiles.isEmpty()) {
        return;
    }

    const EngineProfile profile = currentEngineProfile();
    if (profile.torqueCurve.isEmpty()) {
        return;
    }

    for (const EngineCurvePoint &point : profile.torqueCurve) {
        m_referenceTorqueVsRpmSeries->append(qAbs(point.rpm), point.torqueNm);
    }
}

void MainWindow::updateScenarioSummary()
{
    if (m_scenarios.isEmpty()) {
        m_scenarioSummary->clear();
        return;
    }

    const ScenarioConfig scenario = currentScenario();
    QString text;
    text += QStringLiteral("Параметры задаются на каждую контрольную точку отдельно.\n\n");

    for (int i = 0; i < scenario.points.size(); ++i) {
        const TestPoint point = scenario.points.at(i);
        const QString pointDirection = point.direction == PointDirection::CW ? QStringLiteral("CW") : QStringLiteral("CCW");
        text += QStringLiteral("Точка %1: %2 RPM\n")
                    .arg(i + 1)
                    .arg(point.rpm);
        text += QStringLiteral("  Направление: %1, ток нагрузки: %2 мА, пауза: %3 сек, длительность: %4 сек\n")
                    .arg(pointDirection)
                    .arg(point.normCurrent, 0, 'f', 1)
                    .arg(point.pauseBetweenStepsSec)
                    .arg(point.loadDurationSec);
    }

    m_scenarioSummary->setText(text.trimmed());
    rebuildReferenceTorqueCurve();
}

void MainWindow::updateScenarioCombo()
{
    m_scenarioBox->blockSignals(true);
    m_scenarioBox->clear();
    for (const ScenarioConfig &scenario : m_scenarios) {
        m_scenarioBox->addItem(scenario.name);
    }
    m_selectedScenario = qBound(0, m_selectedScenario, m_scenarios.size() - 1);
    m_scenarioBox->setCurrentIndex(m_selectedScenario);
    m_scenarioBox->blockSignals(false);
}

void MainWindow::addResultRow(const TestResult &result)
{
    const int row = m_resultsTable->rowCount();
    m_resultsTable->insertRow(row);
    m_resultsTable->setItem(row, 0, new QTableWidgetItem(QString::number(result.step)));
    m_resultsTable->setItem(row, 1, new QTableWidgetItem(QString::number(result.rpm)));
    m_resultsTable->setItem(row, 2, new QTableWidgetItem(QString::number(result.torqueNm, 'f', 3)));
    m_resultsTable->setItem(row, 3, new QTableWidgetItem(QString::number(result.powerW, 'f', 1)));
}

void MainWindow::updateStatus()
{
    if (m_results.isEmpty()) {
        m_finalStatus->setText(QStringLiteral("ОЖИДАНИЕ"));
        m_finalStatus->setStyleSheet("background:#607d8b; color:white; font-size:20px; font-weight:bold; padding:8px 18px; border-radius:6px;");
        return;
    }

    m_finalStatus->setText(QStringLiteral("БЕЗ ОЦЕНКИ"));
    m_finalStatus->setStyleSheet("background:#455a64; color:white; font-size:20px; font-weight:bold; padding:8px 18px; border-radius:6px;");
}

void MainWindow::updateConnectionIndicators()
{
    const bool arduino = m_serial->isArduinoConnected();

    m_arduinoStatus->setText(QStringLiteral("Arduino: %1").arg(arduino ? QStringLiteral("OK") : QStringLiteral("OFF")));
    m_arduinoStatus->setStyleSheet(QStringLiteral("padding: 4px 10px; border: 1px solid #666; border-radius: 10px; background:%1; color:white;")
                                       .arg(arduino ? QStringLiteral("#2e7d32") : QStringLiteral("#616161")));

    const bool sensor = m_torqueStand->isSensorConnected();
    m_sensorStatus->setText(QStringLiteral("Датчик: %1").arg(sensor ? QStringLiteral("OK") : QStringLiteral("OFF")));
    m_sensorStatus->setStyleSheet(QStringLiteral("padding: 4px 10px; border: 1px solid #666; border-radius: 10px; background:%1; color:white;")
                                      .arg(sensor ? QStringLiteral("#2e7d32") : QStringLiteral("#616161")));

    const bool csrc = m_torqueStand->isCurrentSourceConnected();
    m_currentSrcStatus->setText(QStringLiteral("Ист.тока: %1").arg(csrc ? QStringLiteral("OK") : QStringLiteral("OFF")));
    m_currentSrcStatus->setStyleSheet(QStringLiteral("padding: 4px 10px; border: 1px solid #666; border-radius: 10px; background:%1; color:white;")
                                          .arg(csrc ? QStringLiteral("#2e7d32") : QStringLiteral("#616161")));
}

void MainWindow::appendConsole(const QString &message)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_console->append(QStringLiteral("[%1] %2").arg(stamp, message));
}

void MainWindow::connectConfiguredPorts()
{
    bool arduinoOk = false;

    // RS-485 порт теперь открывается только через TorqueStand (Modbus RTU),
    // поэтому SerialManager его не трогает.
    m_serial->disconnectAll();

    if (!m_connection.arduinoPort.isEmpty()) {
        arduinoOk = m_serial->connectArduino(m_connection.arduinoPort, m_connection.arduinoBaud);
        if (arduinoOk) {
            appendConsole(QStringLiteral("Arduino: подключена, шагов/об=%1")
                              .arg(m_hardware.microstepsPerRev));

            // Arduino resets on DTR (serial port open) and sends "READY MODE=MANUAL" ~2s later.
            // We wait for that signal to send init commands so STEPS= arrives after the bootloader.
            connect(m_serial, &SerialManager::arduinoReady, this, &MainWindow::sendArduinoInit,
                    Qt::UniqueConnection);

            // Fallback for already-running Arduino that won't reset (e.g. no DTR reset wired).
            // After 3 s, send init if still connected and no READY was received by then.
            QTimer::singleShot(3000, this, [this]() {
                if (m_serial->isArduinoConnected())
                    sendArduinoInit();
            });
        }
    }

    connectModbusDevices();

    updateConnectionIndicators();
    appendConsole(QStringLiteral("Подключение: Arduino=%1")
                      .arg(arduinoOk ? QStringLiteral("OK") : QStringLiteral("OFF")));
}

void MainWindow::sendArduinoInit()
{
    if (!m_serial->isArduinoConnected()) return;
    // Disconnect so a second READY (unlikely but possible) doesn't re-send
    disconnect(m_serial, &SerialManager::arduinoReady, this, &MainWindow::sendArduinoInit);
    // STEPS= switches Arduino to PROGRAM mode automatically, so restore MANUAL after
    m_serial->sendCommand(QStringLiteral("STEPS=%1").arg(m_hardware.microstepsPerRev));
    m_serial->sendCommand(QStringLiteral("MODE=MANUAL"));
    m_serial->sendCommand(QStringLiteral("STATUS"));
    appendConsole(QStringLiteral("Arduino: инициализирована (шагов/об=%1)")
                      .arg(m_hardware.microstepsPerRev));
}

void MainWindow::onOpenSettings()
{
    SettingsDialog dialog(this);
    dialog.setData(m_scenarios,
                   m_selectedScenario,
                   m_engineProfiles,
                   m_selectedEngine,
                   m_connection,
                   m_hardware,
                   m_lastTorque);
    dialog.startCalibrationPolling(m_torqueStand);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    m_scenarios = dialog.scenarios();
    m_selectedScenario = dialog.selectedScenarioIndex();
    m_engineProfiles = dialog.engineProfiles();
    m_selectedEngine = dialog.selectedEngineIndex();
    m_connection = dialog.connectionConfig();
    m_hardware = dialog.hardwareConfig();

    if (dialog.zeroRequested()) {
        m_hardware.torqueOffset += m_lastTorque;
        appendConsole(QStringLiteral("Тарирование выполнено. Смещение: %1 Nm")
                          .arg(m_hardware.torqueOffset, 0, 'f', 3));
    }

    QString saveError;
    if (!saveScenarios(m_scenarios, &saveError)) {
        QMessageBox::warning(this,
                             QStringLiteral("Сохранение сценариев"),
                             QStringLiteral("Не удалось сохранить сценарии: %1").arg(saveError));
    }

    QString enginesSaveError;
    if (!saveEngineProfiles(m_engineProfiles, &enginesSaveError)) {
        QMessageBox::warning(this,
                             QStringLiteral("Сохранение двигателей"),
                             QStringLiteral("Не удалось сохранить профили двигателей: %1").arg(enginesSaveError));
    }

    updateScenarioCombo();
    updateScenarioSummary();
    connectConfiguredPorts();
}

void MainWindow::onExportReport()
{
    if (m_results.isEmpty()) {
        QMessageBox::information(this,
                                 QStringLiteral("Экспорт"),
                                 QStringLiteral("Нет данных для экспорта. Сначала выполните тест."));
        return;
    }

    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Экспорт отчета"),
        QStringLiteral("report_%1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"))),
        QStringLiteral("CSV (*.csv);;PDF (*.pdf)"));

    if (path.isEmpty()) {
        return;
    }

    if (path.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            QMessageBox::warning(this,
                                 QStringLiteral("Экспорт"),
                                 QStringLiteral("Не удалось открыть файл для записи."));
            return;
        }
        QTextStream out(&file);
        out << "Step;RPM;Torque;PowerW\n";
        for (const TestResult &result : m_results) {
            out << result.step << ';'
                << result.rpm << ';'
                << QString::number(result.torqueNm, 'f', 3) << ';'
                << QString::number(result.powerW, 'f', 1) << '\n';
        }
        appendConsole(QStringLiteral("Отчет CSV сохранен: %1").arg(path));
        return;
    }

    QPdfWriter pdf(path);
    pdf.setPageSize(QPageSize(QPageSize::A4));
    pdf.setPageOrientation(QPageLayout::Landscape);
    pdf.setResolution(120);

    QPainter painter(&pdf);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRect pageRect = pdf.pageLayout().paintRectPixels(pdf.resolution());
    const int left = pageRect.left() + 30;
    const int right = pageRect.right() - 30;
    int y = pageRect.top() + 40;

    painter.setPen(Qt::black);
    painter.setFont(QFont(QStringLiteral("Arial"), 16, QFont::Bold));
    painter.drawText(left, y, QStringLiteral("Отчет испытаний шагового двигателя"));
    y += 35;

    painter.setFont(QFont(QStringLiteral("Arial"), 10));
    painter.drawText(left, y, QStringLiteral("Дата: %1").arg(QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm:ss"))));
    y += 20;
    painter.drawText(left, y, QStringLiteral("Сценарий: %1").arg(currentScenario().name));
    y += 20;
    painter.drawText(left, y, QStringLiteral("Двигатель: %1").arg(currentEngineProfile().name));
    y += 20;
    painter.drawText(left, y, QStringLiteral("Статус: %1").arg(m_finalStatus->text()));
    y += 20;
    painter.drawText(left, y, QStringLiteral("Токоррекция: %1 Nm").arg(m_hardware.torqueOffset, 0, 'f', 3));
    y += 30;

    const ScenarioConfig scenario = currentScenario();
    painter.setFont(QFont(QStringLiteral("Arial"), 11, QFont::Bold));
    painter.drawText(left, y, QStringLiteral("Контрольные точки"));
    y += 18;

    painter.setFont(QFont(QStringLiteral("Arial"), 9));
    painter.drawText(left, y, QStringLiteral("№   RPM   Напр.   Ток(мА)   Пауза   Длит."));
    y += 12;
    painter.drawLine(left, y, right, y);
    y += 16;

    for (int i = 0; i < scenario.points.size(); ++i) {
        const TestPoint point = scenario.points.at(i);
        const QString direction = point.direction == PointDirection::CW ? QStringLiteral("CW") : QStringLiteral("CCW");
        painter.drawText(left, y, QStringLiteral("%1   %2   %3   %4   %5   %6")
                                      .arg(i + 1, 2)
                                      .arg(point.rpm, 4)
                                      .arg(direction, 4)
                                      .arg(QString::number(point.normCurrent, 'f', 1), 6)
                                      .arg(point.pauseBetweenStepsSec, 4)
                                      .arg(point.loadDurationSec, 4));
        y += 18;
    }

    y += 12;
    painter.setFont(QFont(QStringLiteral("Arial"), 11, QFont::Bold));
    painter.drawText(left, y, QStringLiteral("Результаты"));
    y += 18;

    painter.setFont(QFont(QStringLiteral("Arial"), 9));
    painter.drawText(left, y, QStringLiteral("Шаг   RPM   Момент(Нм)   Мощность(W)"));
    y += 12;
    painter.drawLine(left, y, right, y);
    y += 16;

    for (const TestResult &result : m_results) {
        painter.drawText(left,
                         y,
                         QStringLiteral("%1   %2   %3   %4")
                             .arg(result.step, 2)
                             .arg(result.rpm, 4)
                             .arg(QString::number(result.torqueNm, 'f', 3), 7)
                             .arg(QString::number(result.powerW, 'f', 1), 7));
        y += 18;
    }

    const int chartTop = pageRect.top() + 40;
    const int chartLeft = pageRect.center().x() + 40;
    const int chartWidth = pageRect.width() / 2 - 80;
    const int chartHeight = pageRect.height() - 120;
    painter.setFont(QFont(QStringLiteral("Arial"), 11, QFont::Bold));
    painter.drawText(chartLeft, chartTop, QStringLiteral("График испытаний"));

    QChartView *activeChart = m_torqueChartView;
    if (m_chartTabs && m_chartTabs->currentWidget()) {
        if (auto *current = qobject_cast<QChartView*>(m_chartTabs->currentWidget())) {
            activeChart = current;
        }
    }

    QPixmap chartPixmap = activeChart ? activeChart->grab() : QPixmap();
    if (!chartPixmap.isNull()) {
        const QSize targetSize(chartWidth, chartHeight - 30);
        QPixmap scaled = chartPixmap.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const QPoint topLeft(chartLeft, chartTop + 20);
        painter.drawPixmap(topLeft, scaled);
    }

    painter.setFont(QFont(QStringLiteral("Arial"), 11, QFont::Bold));
    painter.drawText(left, pageRect.bottom() - 30, QStringLiteral("Итог: %1").arg(m_finalStatus->text()));
    painter.end();

    appendConsole(QStringLiteral("Отчет PDF сохранен: %1").arg(path));
}

void MainWindow::onStartTest()
{
    if (m_testRunning) {
        return;
    }

    if (!m_serial->isArduinoConnected() && !m_torqueStand->isSensorConnected()) {
        QMessageBox::warning(this,
                             QStringLiteral("Запуск теста"),
                             QStringLiteral("Нет связи ни с Arduino, ни с датчиком (Modbus). Настройте подключение перед запуском."));
        appendConsole(QStringLiteral("Запуск отклонен: отсутствует связь с оборудованием"));
        return;
    }

    if (!m_serial->isArduinoConnected()) {
        appendConsole(QStringLiteral("Предупреждение: Arduino не подключена — управление двигателем недоступно"));
    }
    if (!m_torqueStand->isSensorConnected()) {
        appendConsole(QStringLiteral("Предупреждение: Modbus-датчик не подключен — RPM берётся от Arduino, момент и мощность расчётные"));
    }

    if (currentScenario().points.isEmpty()) {
        QMessageBox::warning(this,
                             QStringLiteral("Запуск теста"),
                             QStringLiteral("В сценарии нет контрольных точек."));
        return;
    }

    beginRun();
}

void MainWindow::onStopTest()
{
    // Always stop hardware regardless of test state
    if (m_serial->isArduinoConnected()) {
        m_serial->sendCommand(QStringLiteral("EN=0"));
        m_serial->sendCommand(QStringLiteral("MODE=MANUAL"));
    }
    if (m_torqueStand->isCurrentSourceConnected()) {
        m_torqueStand->writeCurrent(0.0f);
        m_torqueStand->writeControlMode(false); // источник тока → ручное управление
    }

    if (!m_testRunning) {
        return;
    }

    m_timer->stop();
    m_modbusPollTimer->stop();
    m_testRunning = false;
    m_executionState = ExecutionState::Idle;
    appendConsole(QStringLiteral("Тест остановлен оператором"));
    updateStatus();

    saveChartSnapshot();
}

void MainWindow::onModeChanged()
{
    if (m_autoMode->isChecked()) {
        setControlMode(ControlMode::Automatic);
    } else if (m_pcMode->isChecked()) {
        setControlMode(ControlMode::PcControl);
    } else if (m_manualMode->isChecked()) {
        setControlMode(ControlMode::Manual);
    }
}

void MainWindow::onApplyPcControl()
{
    if (m_controlMode != ControlMode::PcControl) {
        return;
    }
    sendPcControlCommand();
}

void MainWindow::onArduinoData(const ArduinoData &data)
{
    // RPM_EFF — фактическая скорость с учётом коррекции замкнутого контура
    m_lastArduinoRpm = static_cast<int>(data.rpmEffective);
}

void MainWindow::onLogMessage(const QString &msg)
{
    if (!msg.trimmed().isEmpty()) {
        appendConsole(msg.trimmed());
    }
}

void MainWindow::onTimerTick()
{
    if (!m_testRunning) {
        return;
    }

    if (m_executionState == ExecutionState::PauseBetweenSteps) {
        m_pauseMsRemaining -= m_timer->interval();
        if (m_pauseMsRemaining <= 0) {
            const ScenarioConfig scenario = currentScenario();
            ++m_currentStep;
            if (m_currentStep >= scenario.points.size()) {
                finishRun();
                return;
            }
            m_executionState = ExecutionState::RunningStep;
            beginStep(m_currentStep);
        }
        return;
    }

    const ScenarioConfig scenario = currentScenario();
    if (m_currentStep < 0 || m_currentStep >= scenario.points.size()) {
        finishRun();
        return;
    }

    const TestPoint point = scenario.points.at(m_currentStep);
    const int dirSign = currentDirectionSign(point);
    m_stepElapsedMs += m_timer->interval();

    if (m_serial->isArduinoConnected()) {
        ++m_arduinoTickCount;

        // REAL_RPM — только от внешнего Modbus-датчика, усреднённое за 2 с (10 тиков).
        // Использовать RPM_EFF самой Arduino как обратную связь нельзя —
        // это создаёт циклическую петлю и нестабильность.
        if (m_torqueStand->isSensorConnected() && m_lastRpm > 0) {
            m_rpmFeedbackSum += m_lastRpm;
            ++m_rpmFeedbackSamples;
        }

        if (m_arduinoTickCount % 10 == 0) {   // каждые 2 с
            if (m_rpmFeedbackSamples > 0) {
                const int avgRpm = static_cast<int>(
                    m_rpmFeedbackSum / m_rpmFeedbackSamples + 0.5);
                m_serial->sendCommand(QStringLiteral("REAL_RPM=%1").arg(avgRpm));
                m_rpmFeedbackSum     = 0.0;
                m_rpmFeedbackSamples = 0;
            }
        }

        if (m_arduinoTickCount % 5 == 0) {    // каждые 1 с
            m_serial->sendCommand(QStringLiteral("STATUS"));
        }
    }

    const bool staleData = !m_lastDataTimer.isValid() || m_lastDataTimer.elapsed() > 750;
    if (staleData) {
        if (m_serial->isArduinoConnected() && m_lastArduinoRpm > 0) {
            // Use Arduino RPM_CUR as fallback when Modbus sensor is unavailable
            const double omega = (2.0 * 3.14159265358979323846 * m_lastArduinoRpm) / 60.0;
            const double estimatedTorque = point.normCurrent * 0.00005; // мА → Н·м (0.05 Нм / 1000 мА)
            processTelemetry(estimatedTorque, m_lastArduinoRpm, estimatedTorque * omega);
        } else if (!m_serial->isArduinoConnected()) {
            // Full simulation: no hardware connected at all
            const double noise = (QRandomGenerator::global()->generateDouble() - 0.5) * 0.05;
            const double progress = qMin(1.0, m_stepElapsedMs / qMax(1.0, point.loadDurationSec * 1000.0));
            const double baseTorque = point.normCurrent * 0.00005 * (0.8 + 0.4 * progress) + noise; // мА → Н·м
            const int simRpm = qMax(0, point.rpm - static_cast<int>(progress * point.rpm * 0.3));
            const double omega = (2.0 * 3.14159265358979323846 * qAbs(simRpm)) / 60.0;
            processTelemetry(baseTorque, simRpm, qAbs(baseTorque) * omega);
        }
        // If Arduino is connected but RPM not yet received — wait, no simulation
    }

    // Проверяем состояние: finishStep мог уже быть вызван из processTelemetry
    if (m_executionState == ExecutionState::RunningStep
        && m_stepElapsedMs >= point.loadDurationSec * 1000) {
        finishStep();
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
//  TorqueStand (Modbus) integration
// ═══════════════════════════════════════════════════════════════════════════════

void MainWindow::connectModbusDevices()
{
    m_torqueStand->disconnectAll();
    m_modbusPollTimer->stop();

    if (m_connection.rs485Port.isEmpty()) {
        updateConnectionIndicators();
        return;
    }

    SerialSettings sensorSettings;
    sensorSettings.portName = m_connection.rs485Port;
    sensorSettings.baudRate = m_connection.rs485Baud;

    bool sensorOk = m_torqueStand->connectSensor(sensorSettings, m_connection.torqueSensorId);

    SerialSettings csSettings;
    csSettings.portName = m_connection.rs485Port;
    csSettings.baudRate = m_connection.rs485Baud;

    bool csOk = m_torqueStand->connectCurrentSource(csSettings, m_connection.currentSourceId);

    updateConnectionIndicators();
    appendConsole(QStringLiteral("Modbus: Датчик=%1, Ист.тока=%2")
                      .arg(sensorOk ? QStringLiteral("OK") : QStringLiteral("OFF"))
                      .arg(csOk ? QStringLiteral("OK") : QStringLiteral("OFF")));

    if (sensorOk) {
        m_modbusPollTimer->start();
    }

    // After reconnecting the current source, restore the control mode so that
    // m_modbusControlActive matches the current UI mode. Without this, if the
    // user was already in PcControl/Automatic when the device reconnected,
    // writeCurrent() would be silently blocked by the stale flag.
    if (csOk) {
        m_torqueStand->writeControlMode(m_controlMode != ControlMode::Manual);
    }
}

void MainWindow::onSensorData(const DynReadings &data)
{
    m_lastDataTimer.restart();
    const double torque = static_cast<double>(data.torque);
    const int rpm = static_cast<int>(data.speed);
    const double powerW = static_cast<double>(data.power) * 1000.0; // kW → W
    processTelemetry(torque, rpm, powerW);
}

void MainWindow::onCurrentSourceData(const CurrentSourceReadings &data)
{
    appendConsole(QStringLiteral("Ист.тока: измерено %1 A").arg(data.measured, 0, 'f', 2));
}

void MainWindow::onTorqueStandError(const QString &device, const QString &message)
{
    appendConsole(QStringLiteral("Ошибка [%1]: %2").arg(device, message));
}

void MainWindow::onPollModbus()
{
    if (m_torqueStand->isSensorConnected()) {
        m_torqueStand->readSensor();
    }
}