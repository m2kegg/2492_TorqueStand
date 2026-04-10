#include "settingsdialog.h"
#include "TorqueStand.h"

#include <algorithm>
#include <functional>

#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QItemSelectionModel>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QString directionDisplay(PointDirection direction)
{
    switch (direction) {
    case PointDirection::CW:
        return QStringLiteral("CW");
    case PointDirection::CCW:
        return QStringLiteral("CCW");
    }
    return QStringLiteral("CW");
}

PointDirection directionFromDisplay(const QString &value)
{
    if (value.compare(QStringLiteral("CW"), Qt::CaseInsensitive) == 0) {
        return PointDirection::CW;
    }
    if (value.compare(QStringLiteral("CCW"), Qt::CaseInsensitive) == 0) {
        return PointDirection::CCW;
    }
    return PointDirection::CW;
}

QComboBox *createDirectionCombo(QWidget *parent, PointDirection direction)
{
    auto *combo = new QComboBox(parent);
    combo->addItem(QStringLiteral("CW"));
    combo->addItem(QStringLiteral("CCW"));
    combo->setCurrentText(directionDisplay(direction));
    return combo;
}
}

SettingsDialog::SettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    buildUi();
}

SettingsDialog::~SettingsDialog()
{
    if (m_calibTimer) {
        m_calibTimer->stop();
    }
    if (m_torqueStand) {
        disconnect(m_torqueStand, &TorqueStand::sensorDataReady,
                   this, &SettingsDialog::onSensorDataForCalib);
    }
}

void SettingsDialog::setData(const QVector<ScenarioConfig> &scenarios,
                             int selectedScenario,
                             const QVector<EngineProfile> &engineProfiles,
                             int selectedEngine,
                             const ConnectionConfig &connection,
                             const HardwareConfig &hardware,
                             double currentTorque)
{
    m_scenarios = scenarios;
    if (m_scenarios.isEmpty()) {
        m_scenarios = defaultScenarios();
    }

    m_selectedScenarioIndex = qBound(0, selectedScenario, m_scenarios.size() - 1);
    m_engineProfiles = engineProfiles;
    if (m_engineProfiles.isEmpty()) {
        m_engineProfiles = defaultEngineProfiles();
    }
    m_selectedEngineIndex = qBound(0, selectedEngine, m_engineProfiles.size() - 1);
    m_connection = connection;
    m_hardware = hardware;

    m_arduinoPortEdit->setText(m_connection.arduinoPort);
    m_arduinoBaudSpin->setValue(m_connection.arduinoBaud);
    m_rs485PortEdit->setText(m_connection.rs485Port);
    m_rs485BaudSpin->setValue(m_connection.rs485Baud);
    m_sensorIdSpin->setValue(m_connection.torqueSensorId);
    m_currentSourceIdSpin->setValue(m_connection.currentSourceId);

    const QList<int> microstepsValues = {200, 400, 800, 1600, 3200, 6400};
    int idx = microstepsValues.indexOf(m_hardware.microstepsPerRev);
    if (idx < 0) {
        idx = microstepsValues.indexOf(1600);
    }
    m_microstepsCombo->setCurrentIndex(idx);
    m_maxRpmSpin->setValue(m_hardware.maxRpm);
    m_maxTorqueSpin->setValue(m_hardware.maxTorque);

    m_currentTorqueLabel->setText(
        QString::number(currentTorque, 'f', 3) + QStringLiteral(" Nm"));

    refreshScenarioCombo();
    m_scenarioSelector->blockSignals(true);
    m_scenarioSelector->setCurrentIndex(m_selectedScenarioIndex);
    m_scenarioSelector->blockSignals(false);
    loadScenarioToUi(m_scenarios.at(m_selectedScenarioIndex));

    refreshEngineCombo();
    m_engineSelector->blockSignals(true);
    m_engineSelector->setCurrentIndex(m_selectedEngineIndex);
    m_engineSelector->blockSignals(false);
    loadEngineToUi(m_engineProfiles.at(m_selectedEngineIndex));
}

QVector<ScenarioConfig> SettingsDialog::scenarios() const
{
    return m_scenarios;
}

int SettingsDialog::selectedScenarioIndex() const
{
    return m_selectedScenarioIndex;
}

QVector<EngineProfile> SettingsDialog::engineProfiles() const
{
    return m_engineProfiles;
}

int SettingsDialog::selectedEngineIndex() const
{
    return m_selectedEngineIndex;
}

ConnectionConfig SettingsDialog::connectionConfig() const
{
    return m_connection;
}

HardwareConfig SettingsDialog::hardwareConfig() const
{
    return m_hardware;
}

bool SettingsDialog::zeroRequested() const
{
    return m_zeroRequested;
}

void SettingsDialog::onScenarioChanged(int index)
{
    if (index < 0 || index >= m_scenarios.size()) {
        return;
    }

    // Save edits into previously selected scenario before switching UI.
    saveCurrentScenarioBack(m_selectedScenarioIndex);
    m_selectedScenarioIndex = index;
    loadScenarioToUi(m_scenarios.at(index));
}

void SettingsDialog::onCreateScenario()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this,
                                               QStringLiteral("Новый сценарий"),
                                               QStringLiteral("Имя сценария:"),
                                               QLineEdit::Normal,
                                               QStringLiteral("Новый сценарий"),
                                               &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    saveCurrentScenarioBack(m_selectedScenarioIndex);

    ScenarioConfig scenario;

    QString finalName = name.trimmed();
    int suffix = 2;
    auto hasName = [this](const QString &candidate) {
        for (const ScenarioConfig &existing : m_scenarios) {
            if (existing.name.compare(candidate, Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
        return false;
    };
    while (hasName(finalName)) {
        finalName = QStringLiteral("%1 (%2)").arg(name.trimmed()).arg(suffix++);
    }

    scenario.name = finalName;
    scenario.points.clear();
    m_scenarios.append(scenario);
    m_selectedScenarioIndex = m_scenarios.size() - 1;
    refreshScenarioCombo();
    m_scenarioSelector->setCurrentIndex(m_selectedScenarioIndex);
}

void SettingsDialog::onAddPoint()
{
    const int row = m_pointsTable->rowCount();
    m_pointsTable->insertRow(row);

    m_pointsTable->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
    m_pointsTable->setItem(row, 1, new QTableWidgetItem("100"));
    m_pointsTable->setCellWidget(row, 2, createDirectionCombo(m_pointsTable, PointDirection::CW));
    m_pointsTable->setItem(row, 3, new QTableWidgetItem("50"));
    m_pointsTable->setItem(row, 4, new QTableWidgetItem("2"));
    m_pointsTable->setItem(row, 5, new QTableWidgetItem("10"));
}

void SettingsDialog::onDeleteSelectedPoint()
{
    const QModelIndexList indexes = m_pointsTable->selectionModel()
                                        ? m_pointsTable->selectionModel()->selectedRows()
                                        : QModelIndexList();
    if (indexes.isEmpty()) {
        return;
    }

    QVector<int> rows;
    rows.reserve(indexes.size());
    for (const QModelIndex &index : indexes) {
        rows.append(index.row());
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>());

    for (int row : rows) {
        if (row >= 0 && row < m_pointsTable->rowCount()) {
            m_pointsTable->removeRow(row);
        }
    }

    for (int i = 0; i < m_pointsTable->rowCount(); ++i) {
        if (QTableWidgetItem *item = m_pointsTable->item(i, 0)) {
            item->setText(QString::number(i + 1));
        }
    }
}

void SettingsDialog::onSaveAs()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this,
                                               QStringLiteral("Сохранить сценарий"),
                                               QStringLiteral("Имя нового сценария:"),
                                               QLineEdit::Normal,
                                               QStringLiteral("Новый сценарий"),
                                               &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    saveCurrentScenarioBack(m_selectedScenarioIndex);
    ScenarioConfig scenario = scenarioFromUi();
    scenario.name = name.trimmed();
    m_scenarios.append(scenario);
    m_selectedScenarioIndex = m_scenarios.size() - 1;
    refreshScenarioCombo();
    m_scenarioSelector->setCurrentIndex(m_selectedScenarioIndex);
    loadScenarioToUi(m_scenarios.at(m_selectedScenarioIndex));
}

void SettingsDialog::onDeleteScenario()
{
    if (m_scenarios.size() <= 1) {
        QMessageBox::warning(this,
                             QStringLiteral("Удаление запрещено"),
                             QStringLiteral("Нельзя удалить последний сценарий."));
        return;
    }

    const int idx = m_scenarioSelector->currentIndex();
    if (idx < 0 || idx >= m_scenarios.size()) {
        return;
    }

    m_scenarios.removeAt(idx);
    m_selectedScenarioIndex = qBound(0, m_selectedScenarioIndex, m_scenarios.size() - 1);
    refreshScenarioCombo();
    m_scenarioSelector->setCurrentIndex(m_selectedScenarioIndex);
}

void SettingsDialog::onSetZero()
{
    m_zeroRequested = true;
    QMessageBox::information(this,
                             QStringLiteral("Тарирование"),
                             QStringLiteral("Текущее значение будет принято за 0.00 Nm после применения настроек."));
}

void SettingsDialog::onEngineChanged(int index)
{
    if (index < 0 || index >= m_engineProfiles.size()) {
        return;
    }

    saveCurrentEngineBack(m_selectedEngineIndex);
    m_selectedEngineIndex = index;
    loadEngineToUi(m_engineProfiles.at(index));
}

void SettingsDialog::onCreateEngine()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this,
                                               QStringLiteral("Новый двигатель"),
                                               QStringLiteral("Название двигателя:"),
                                               QLineEdit::Normal,
                                               QStringLiteral("Новый двигатель"),
                                               &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    saveCurrentEngineBack(m_selectedEngineIndex);

    EngineProfile profile;
    QString finalName = name.trimmed();
    int suffix = 2;
    auto hasName = [this](const QString &candidate) {
        for (const EngineProfile &existing : m_engineProfiles) {
            if (existing.name.compare(candidate, Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
        return false;
    };
    while (hasName(finalName)) {
        finalName = QStringLiteral("%1 (%2)").arg(name.trimmed()).arg(suffix++);
    }
    profile.name = finalName;
    profile.torqueCurve = {
        {100, 0.10},
        {1000, 0.06},
        {2000, 0.03}
    };

    m_engineProfiles.append(profile);
    m_selectedEngineIndex = m_engineProfiles.size() - 1;
    refreshEngineCombo();
    m_engineSelector->setCurrentIndex(m_selectedEngineIndex);
}

void SettingsDialog::onAddCurvePoint()
{
    const int row = m_curveTable->rowCount();
    m_curveTable->insertRow(row);
    m_curveTable->setItem(row, 0, new QTableWidgetItem(QString::number((row + 1) * 100)));
    m_curveTable->setItem(row, 1, new QTableWidgetItem("0.05"));
}

void SettingsDialog::onDeleteCurvePoint()
{
    const QModelIndexList indexes = m_curveTable->selectionModel()
                                        ? m_curveTable->selectionModel()->selectedRows()
                                        : QModelIndexList();
    if (indexes.isEmpty()) {
        return;
    }

    QVector<int> rows;
    rows.reserve(indexes.size());
    for (const QModelIndex &index : indexes) {
        rows.append(index.row());
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int row : rows) {
        if (row >= 0 && row < m_curveTable->rowCount()) {
            m_curveTable->removeRow(row);
        }
    }
}

void SettingsDialog::accept()
{
    saveCurrentScenarioBack(m_selectedScenarioIndex);
    saveCurrentEngineBack(m_selectedEngineIndex);

    m_connection.arduinoPort = m_arduinoPortEdit->text().trimmed();
    m_connection.arduinoBaud = m_arduinoBaudSpin->value();
    m_connection.rs485Port = m_rs485PortEdit->text().trimmed();
    m_connection.rs485Baud = m_rs485BaudSpin->value();
    m_connection.torqueSensorId = m_sensorIdSpin->value();
    m_connection.currentSourceId = m_currentSourceIdSpin->value();

    m_hardware.microstepsPerRev = m_microstepsCombo->currentText().toInt();
    m_hardware.maxRpm = m_maxRpmSpin->value();
    m_hardware.maxTorque = m_maxTorqueSpin->value();

    QDialog::accept();
}

void SettingsDialog::startCalibrationPolling(TorqueStand *stand)
{
    m_torqueStand = stand;
    if (!m_torqueStand)
        return;

    connect(m_torqueStand, &TorqueStand::sensorDataReady,
            this, &SettingsDialog::onSensorDataForCalib);

    m_calibTimer = new QTimer(this);
    m_calibTimer->setInterval(5000);
    connect(m_calibTimer, &QTimer::timeout, this, &SettingsDialog::onCalibTimerTick);
    m_calibTimer->start();

    // Немедленный первый опрос
    onCalibTimerTick();
}

void SettingsDialog::onCalibTimerTick()
{
    if (!m_torqueStand)
        return;

    if (m_torqueStand->isSensorConnected()) {
        m_sensorStatusLabel->setText(QStringLiteral("Датчик: подключён"));
        m_sensorStatusLabel->setStyleSheet(
            QStringLiteral("color: #2e7d32; font-weight: bold;"));
        m_torqueStand->readSensor();
    } else {
        m_sensorStatusLabel->setText(QStringLiteral("Датчик: не подключён"));
        m_sensorStatusLabel->setStyleSheet(
            QStringLiteral("color: #c62828; font-weight: bold;"));
        m_currentTorqueLabel->setText(QStringLiteral("— Nm"));
        m_currentRpmLabel->setText(QStringLiteral("— RPM"));
        m_lastUpdatedLabel->setText(QStringLiteral("Нет данных"));
    }
}

void SettingsDialog::onSensorDataForCalib(const DynReadings &data)
{
    m_currentTorqueLabel->setText(
        QString::number(data.torque, 'f', 3) + QStringLiteral(" Nm"));
    m_currentRpmLabel->setText(
        QString::number(static_cast<int>(data.speed)) + QStringLiteral(" RPM"));
    m_lastUpdatedLabel->setText(
        QStringLiteral("Обновлено: ") +
        QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")));
}

void SettingsDialog::buildUi()
{
    setWindowTitle(QStringLiteral("Настройки системы и сценариев"));
    resize(980, 680);

    auto *root = new QVBoxLayout(this);

    auto *tabs = new QTabWidget(this);
    root->addWidget(tabs, 1);

    auto *connectionTab = new QWidget(this);
    auto *connectionLayout = new QFormLayout(connectionTab);
    m_arduinoPortEdit = new QLineEdit(connectionTab);
    m_arduinoBaudSpin = new QSpinBox(connectionTab);
    m_arduinoBaudSpin->setRange(1200, 921600);
    m_arduinoBaudSpin->setSingleStep(1200);
    m_arduinoBaudSpin->setValue(9600);

    m_rs485PortEdit = new QLineEdit(connectionTab);
    m_rs485BaudSpin = new QSpinBox(connectionTab);
    m_rs485BaudSpin->setRange(1200, 921600);
    m_rs485BaudSpin->setSingleStep(1200);
    m_rs485BaudSpin->setValue(115200);

    m_sensorIdSpin = new QSpinBox(connectionTab);
    m_sensorIdSpin->setRange(1, 247);
    m_sensorIdSpin->setValue(1);

    m_currentSourceIdSpin = new QSpinBox(connectionTab);
    m_currentSourceIdSpin->setRange(1, 247);
    m_currentSourceIdSpin->setValue(2);

    connectionLayout->addRow(QStringLiteral("COM Arduino:"), m_arduinoPortEdit);
    connectionLayout->addRow(QStringLiteral("Baud Arduino:"), m_arduinoBaudSpin);
    connectionLayout->addRow(QStringLiteral("COM RS-485:"), m_rs485PortEdit);
    connectionLayout->addRow(QStringLiteral("Baud RS-485:"), m_rs485BaudSpin);
    connectionLayout->addRow(QStringLiteral("Modbus ID датчика момента:"), m_sensorIdSpin);
    connectionLayout->addRow(QStringLiteral("Modbus ID источника тока:"), m_currentSourceIdSpin);
    tabs->addTab(connectionTab, QStringLiteral("Подключение"));

    auto *hardwareTab = new QWidget(this);
    auto *hardwareLayout = new QFormLayout(hardwareTab);
    m_microstepsCombo = new QComboBox(hardwareTab);
    m_microstepsCombo->addItems({"200", "400", "800", "1600", "3200", "6400"});
    m_maxRpmSpin = new QSpinBox(hardwareTab);
    m_maxRpmSpin->setRange(10, 10000);
    m_maxRpmSpin->setValue(1000);

    m_maxTorqueSpin = new QDoubleSpinBox(hardwareTab);
    m_maxTorqueSpin->setRange(0.1, 50.0);
    m_maxTorqueSpin->setDecimals(2);
    m_maxTorqueSpin->setSingleStep(0.1);
    m_maxTorqueSpin->setValue(3.0);

    hardwareLayout->addRow(QStringLiteral("Микрошаг (имп/об):"), m_microstepsCombo);
    hardwareLayout->addRow(QStringLiteral("Максимально разрешенные RPM:"), m_maxRpmSpin);
    hardwareLayout->addRow(QStringLiteral("Максимальный момент (Nm):"), m_maxTorqueSpin);
    tabs->addTab(hardwareTab, QStringLiteral("Параметры железа"));

    auto *scenarioTab = new QWidget(this);
    auto *scenarioRoot = new QVBoxLayout(scenarioTab);

    auto *scenarioTop = new QHBoxLayout();
    scenarioTop->addWidget(new QLabel(QStringLiteral("Выбранный сценарий:"), scenarioTab));
    m_scenarioSelector = new QComboBox(scenarioTab);
    scenarioTop->addWidget(m_scenarioSelector, 1);

    auto *newScenarioButton = new QPushButton(QStringLiteral("Новый сценарий"), scenarioTab);
    auto *saveAsButton = new QPushButton(QStringLiteral("Сохранить как..."), scenarioTab);
    auto *deleteScenarioButton = new QPushButton(QStringLiteral("Удалить"), scenarioTab);
    scenarioTop->addWidget(newScenarioButton);
    scenarioTop->addWidget(saveAsButton);
    scenarioTop->addWidget(deleteScenarioButton);
    scenarioRoot->addLayout(scenarioTop);

    m_pointsTable = new QTableWidget(scenarioTab);
    m_pointsTable->setColumnCount(6);
    m_pointsTable->setHorizontalHeaderLabels({
        QStringLiteral("Шаг"),
        QStringLiteral("Целевые RPM"),
        QStringLiteral("Направление"),
        QStringLiteral("Ток нагрузки (мА)"),
        QStringLiteral("Пауза, сек"),
        QStringLiteral("Длительность, сек")
    });
    m_pointsTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_pointsTable->verticalHeader()->setVisible(false);
    m_pointsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_pointsTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    scenarioRoot->addWidget(m_pointsTable, 1);

    auto *pointsButtons = new QHBoxLayout();
    auto *addPointButton = new QPushButton(QStringLiteral("+ Добавить контрольную точку"), scenarioTab);
    auto *deletePointButton = new QPushButton(QStringLiteral("Удалить выбранную точку"), scenarioTab);
    pointsButtons->addWidget(addPointButton);
    pointsButtons->addWidget(deletePointButton);
    pointsButtons->addStretch();
    scenarioRoot->addLayout(pointsButtons);

    tabs->addTab(scenarioTab, QStringLiteral("Редактор сценариев"));

    auto *enginesTab = new QWidget(this);
    auto *enginesRoot = new QVBoxLayout(enginesTab);

    auto *engineTop = new QHBoxLayout();
    engineTop->addWidget(new QLabel(QStringLiteral("Двигатель:"), enginesTab));
    m_engineSelector = new QComboBox(enginesTab);
    engineTop->addWidget(m_engineSelector, 1);
    auto *newEngineButton = new QPushButton(QStringLiteral("Добавить двигатель"), enginesTab);
    engineTop->addWidget(newEngineButton);
    enginesRoot->addLayout(engineTop);

    m_curveTable = new QTableWidget(enginesTab);
    m_curveTable->setColumnCount(2);
    m_curveTable->setHorizontalHeaderLabels({
        QStringLiteral("RPM"),
        QStringLiteral("Эталонный момент (Nm)")
    });
    m_curveTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_curveTable->verticalHeader()->setVisible(false);
    m_curveTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_curveTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    enginesRoot->addWidget(m_curveTable, 1);

    auto *curveButtons = new QHBoxLayout();
    auto *addCurvePointButton = new QPushButton(QStringLiteral("+ Добавить точку эталона"), enginesTab);
    auto *deleteCurvePointButton = new QPushButton(QStringLiteral("Удалить выбранную точку"), enginesTab);
    curveButtons->addWidget(addCurvePointButton);
    curveButtons->addWidget(deleteCurvePointButton);
    curveButtons->addStretch();
    enginesRoot->addLayout(curveButtons);

    tabs->addTab(enginesTab, QStringLiteral("Двигатели и эталон"));

    auto *calibrationTab = new QWidget(this);
    auto *calibrationLayout = new QVBoxLayout(calibrationTab);
    calibrationLayout->setSpacing(10);

    m_sensorStatusLabel = new QLabel(QStringLiteral("Датчик: —"), calibrationTab);
    m_sensorStatusLabel->setStyleSheet(QStringLiteral("font-weight: bold;"));
    calibrationLayout->addWidget(m_sensorStatusLabel);

    calibrationLayout->addWidget(new QLabel(QStringLiteral("Момент:"), calibrationTab));
    m_currentTorqueLabel = new QLabel(QStringLiteral("— Nm"), calibrationTab);
    m_currentTorqueLabel->setStyleSheet(
        QStringLiteral("font-size: 28px; font-weight: bold; color: #1565c0;"));
    calibrationLayout->addWidget(m_currentTorqueLabel);

    calibrationLayout->addWidget(new QLabel(QStringLiteral("Обороты:"), calibrationTab));
    m_currentRpmLabel = new QLabel(QStringLiteral("— RPM"), calibrationTab);
    m_currentRpmLabel->setStyleSheet(
        QStringLiteral("font-size: 28px; font-weight: bold; color: #1565c0;"));
    calibrationLayout->addWidget(m_currentRpmLabel);

    m_lastUpdatedLabel = new QLabel(QStringLiteral("Ожидание первого опроса..."), calibrationTab);
    m_lastUpdatedLabel->setStyleSheet(QStringLiteral("color: #757575; font-size: 11px;"));
    calibrationLayout->addWidget(m_lastUpdatedLabel);

    calibrationLayout->addSpacing(10);

    auto *refreshButton = new QPushButton(
        QStringLiteral("Обновить сейчас"), calibrationTab);
    calibrationLayout->addWidget(refreshButton);

    calibrationLayout->addSpacing(16);
    calibrationLayout->addWidget(
        new QLabel(QStringLiteral("Тарирование нуля:"), calibrationTab));
    calibrationLayout->addWidget(
        new QLabel(
            QStringLiteral("Снимите нагрузку с датчика, затем нажмите кнопку."),
            calibrationTab));
    auto *zeroButton = new QPushButton(
        QStringLiteral("Установить ноль (тарирование)"), calibrationTab);
    calibrationLayout->addWidget(zeroButton);

    calibrationLayout->addStretch();
    tabs->addTab(calibrationTab, QStringLiteral("Калибровка"));

    connect(refreshButton, &QPushButton::clicked,
            this, &SettingsDialog::onCalibTimerTick);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Применить и сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
    root->addWidget(buttons);

    connect(m_scenarioSelector, qOverload<int>(&QComboBox::currentIndexChanged), this, &SettingsDialog::onScenarioChanged);
    connect(newScenarioButton, &QPushButton::clicked, this, &SettingsDialog::onCreateScenario);
    connect(addPointButton, &QPushButton::clicked, this, &SettingsDialog::onAddPoint);
    connect(deletePointButton, &QPushButton::clicked, this, &SettingsDialog::onDeleteSelectedPoint);
    connect(saveAsButton, &QPushButton::clicked, this, &SettingsDialog::onSaveAs);
    connect(deleteScenarioButton, &QPushButton::clicked, this, &SettingsDialog::onDeleteScenario);
    connect(zeroButton, &QPushButton::clicked, this, &SettingsDialog::onSetZero);
    connect(m_engineSelector, qOverload<int>(&QComboBox::currentIndexChanged), this, &SettingsDialog::onEngineChanged);
    connect(newEngineButton, &QPushButton::clicked, this, &SettingsDialog::onCreateEngine);
    connect(addCurvePointButton, &QPushButton::clicked, this, &SettingsDialog::onAddCurvePoint);
    connect(deleteCurvePointButton, &QPushButton::clicked, this, &SettingsDialog::onDeleteCurvePoint);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
}

void SettingsDialog::loadScenarioToUi(const ScenarioConfig &scenario)
{
    m_pointsTable->setRowCount(0);
    for (int i = 0; i < scenario.points.size(); ++i) {
        const TestPoint &point = scenario.points.at(i);
        m_pointsTable->insertRow(i);
        m_pointsTable->setItem(i, 0, new QTableWidgetItem(QString::number(i + 1)));
        m_pointsTable->setItem(i, 1, new QTableWidgetItem(QString::number(point.rpm)));
        m_pointsTable->setCellWidget(i, 2, createDirectionCombo(m_pointsTable, point.direction));
        m_pointsTable->setItem(i, 3, new QTableWidgetItem(QString::number(point.normCurrent, 'f', 2)));
        m_pointsTable->setItem(i, 4, new QTableWidgetItem(QString::number(point.pauseBetweenStepsSec)));
        m_pointsTable->setItem(i, 5, new QTableWidgetItem(QString::number(point.loadDurationSec)));
    }
}

ScenarioConfig SettingsDialog::scenarioFromUi() const
{
    ScenarioConfig scenario;
    scenario.name = m_scenarioSelector->currentData().toString();
    if (scenario.name.isEmpty()) {
        scenario.name = m_scenarioSelector->currentText();
    }

    for (int row = 0; row < m_pointsTable->rowCount(); ++row) {
        TestPoint point;
        point.rpm = m_pointsTable->item(row, 1) ? m_pointsTable->item(row, 1)->text().toInt() : 0;
        if (auto *directionCombo = qobject_cast<QComboBox *>(m_pointsTable->cellWidget(row, 2))) {
            point.direction = directionFromDisplay(directionCombo->currentText());
        } else {
            point.direction = PointDirection::CW;
        }
        point.normCurrent = qBound(0.0, m_pointsTable->item(row, 3) ? m_pointsTable->item(row, 3)->text().toDouble() : 0.0, 100.0);
        point.pauseBetweenStepsSec = m_pointsTable->item(row, 4) ? m_pointsTable->item(row, 4)->text().toInt() : 2;
        point.loadDurationSec = m_pointsTable->item(row, 5) ? m_pointsTable->item(row, 5)->text().toInt() : 10;
        if (point.rpm > 0) {
            scenario.points.append(point);
        }
    }

    return scenario;
}

void SettingsDialog::saveCurrentScenarioBack(int scenarioIndex)
{
    const int idx = scenarioIndex;
    if (idx < 0 || idx >= m_scenarios.size()) {
        return;
    }

    ScenarioConfig updated = scenarioFromUi();
    // Keep scenario identity stable when switching combo selection.
    updated.name = m_scenarios.at(idx).name;
    m_scenarios[idx] = updated;
}

void SettingsDialog::refreshScenarioCombo()
{
    m_scenarioSelector->blockSignals(true);
    m_scenarioSelector->clear();
    for (const ScenarioConfig &scenario : m_scenarios) {
        m_scenarioSelector->addItem(scenario.name, scenario.name);
    }
    m_scenarioSelector->blockSignals(false);
}

void SettingsDialog::loadEngineToUi(const EngineProfile &profile)
{
    m_curveTable->setRowCount(0);
    for (int i = 0; i < profile.torqueCurve.size(); ++i) {
        const EngineCurvePoint &point = profile.torqueCurve.at(i);
        m_curveTable->insertRow(i);
        m_curveTable->setItem(i, 0, new QTableWidgetItem(QString::number(point.rpm)));
        m_curveTable->setItem(i, 1, new QTableWidgetItem(QString::number(point.torqueNm, 'f', 3)));
    }
}

EngineProfile SettingsDialog::engineFromUi() const
{
    EngineProfile profile;
    profile.name = m_engineSelector->currentData().toString();
    if (profile.name.isEmpty()) {
        profile.name = m_engineSelector->currentText();
    }

    for (int row = 0; row < m_curveTable->rowCount(); ++row) {
        EngineCurvePoint point;
        point.rpm = m_curveTable->item(row, 0) ? m_curveTable->item(row, 0)->text().toInt() : 0;
        point.torqueNm = m_curveTable->item(row, 1) ? m_curveTable->item(row, 1)->text().toDouble() : 0.0;
        if (point.rpm > 0) {
            profile.torqueCurve.append(point);
        }
    }
    return profile;
}

void SettingsDialog::saveCurrentEngineBack(int engineIndex)
{
    if (engineIndex < 0 || engineIndex >= m_engineProfiles.size()) {
        return;
    }
    EngineProfile updated = engineFromUi();
    updated.name = m_engineProfiles.at(engineIndex).name;
    m_engineProfiles[engineIndex] = updated;
}

void SettingsDialog::refreshEngineCombo()
{
    m_engineSelector->blockSignals(true);
    m_engineSelector->clear();
    for (const EngineProfile &profile : m_engineProfiles) {
        m_engineSelector->addItem(profile.name, profile.name);
    }
    m_engineSelector->blockSignals(false);
}
