#include "testscenario.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {
QJsonObject pointToJson(const TestPoint &point)
{
	QJsonObject obj;
	obj["rpm"] = point.rpm;
	obj["normCurrent"] = point.normCurrent;
	obj["direction"] = pointDirectionToString(point.direction);
	obj["pauseBetweenStepsSec"] = point.pauseBetweenStepsSec;
	obj["loadDurationSec"] = point.loadDurationSec;
	return obj;
}

TestPoint pointFromJson(const QJsonObject &obj,
						int defaultPause,
						int defaultDuration)
{
	TestPoint point;
	point.rpm = obj.value("rpm").toInt();
	point.normCurrent = obj.value("normCurrent").toDouble();
	point.direction = pointDirectionFromString(obj.value("direction").toString("CW"));
	point.pauseBetweenStepsSec = obj.value("pauseBetweenStepsSec").toInt(defaultPause);
	point.loadDurationSec = obj.value("loadDurationSec").toInt(defaultDuration);
	if (point.normCurrent <= 0.0) {
		point.normCurrent = 50.0;
	}
	return point;
}

QJsonObject scenarioToJson(const ScenarioConfig &scenario)
{
	QJsonObject obj;
	obj["name"] = scenario.name;

	QJsonArray points;
	for (const TestPoint &point : scenario.points) {
		points.append(pointToJson(point));
	}
	obj["points"] = points;
	return obj;
}

ScenarioConfig scenarioFromJson(const QJsonObject &obj)
{
	ScenarioConfig scenario;
	scenario.name = obj.value("name").toString();

	const int legacyPause = obj.value("pauseBetweenStepsSec").toInt(2);
	const int legacyDuration = obj.value("loadDurationSec").toInt(10);

	const QJsonArray points = obj.value("points").toArray();
	for (const QJsonValue &value : points) {
		scenario.points.append(pointFromJson(value.toObject(), legacyPause, legacyDuration));
	}
	return scenario;
}

QJsonObject engineCurvePointToJson(const EngineCurvePoint &point)
{
	QJsonObject obj;
	obj["rpm"] = point.rpm;
	obj["torqueNm"] = point.torqueNm;
	return obj;
}

EngineCurvePoint engineCurvePointFromJson(const QJsonObject &obj)
{
	EngineCurvePoint point;
	point.rpm = obj.value("rpm").toInt();
	point.torqueNm = obj.value("torqueNm").toDouble();
	return point;
}

QJsonObject engineProfileToJson(const EngineProfile &profile)
{
	QJsonObject obj;
	obj["name"] = profile.name;
	QJsonArray curve;
	for (const EngineCurvePoint &point : profile.torqueCurve) {
		curve.append(engineCurvePointToJson(point));
	}
	obj["torqueCurve"] = curve;
	return obj;
}

EngineProfile engineProfileFromJson(const QJsonObject &obj)
{
	EngineProfile profile;
	profile.name = obj.value("name").toString();
	const QJsonArray curve = obj.value("torqueCurve").toArray();
	for (const QJsonValue &value : curve) {
		if (value.isObject()) {
			profile.torqueCurve.append(engineCurvePointFromJson(value.toObject()));
		}
	}
	return profile;
}
}

QString pointDirectionToString(PointDirection direction)
{
	switch (direction) {
	case PointDirection::CW:
		return "CW";
	case PointDirection::CCW:
		return "CCW";
	}
	return "CW";
}

PointDirection pointDirectionFromString(const QString &value)
{
	if (value.compare("CW", Qt::CaseInsensitive) == 0) {
		return PointDirection::CW;
	}
	if (value.compare("CCW", Qt::CaseInsensitive) == 0) {
		return PointDirection::CCW;
	}
	return PointDirection::CW;
}

QString scenarioStoragePath()
{
	const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	QDir().mkpath(dir);
	return dir + "/scenarios.json";
}

QString engineProfilesStoragePath()
{
	const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	QDir().mkpath(dir);
	return dir + "/engine_profiles.json";
}

QVector<ScenarioConfig> defaultScenarios()
{
	ScenarioConfig nema17;
	nema17.name = "NEMA 17 - Базовый 5 точек";
	nema17.points = {
		{100, 50.0, PointDirection::CW, 2, 10},
		{200, 50.0, PointDirection::CW, 2, 10},
		{300, 50.0, PointDirection::CW, 2, 10},
		{400, 50.0, PointDirection::CW, 2, 10},
		{500, 50.0, PointDirection::CW, 2, 10}
	};

	ScenarioConfig nema17Reverse;
	nema17Reverse.name = "NEMA 17 - Реверс 5 точек";
	nema17Reverse.points = {
		{100, 50.0, PointDirection::CCW, 2, 10},
		{200, 50.0, PointDirection::CCW, 2, 10},
		{300, 50.0, PointDirection::CCW, 2, 10},
		{400, 50.0, PointDirection::CCW, 2, 10},
		{500, 50.0, PointDirection::CCW, 2, 10}
	};

	ScenarioConfig nema23;
	nema23.name = "NEMA 23 - Базовый 3 точки";
	nema23.points = {
		{150, 80.0, PointDirection::CW, 2, 8},
		{300, 80.0, PointDirection::CW, 2, 8},
		{450, 80.0, PointDirection::CW, 2, 8}
	};

	ScenarioConfig stress;
	stress.name = "Стресс-тест - 6 точек";
	stress.points = {
		{100, 100.0, PointDirection::CW, 2, 12},
		{200, 100.0, PointDirection::CW, 2, 12},
		{300, 100.0, PointDirection::CW, 2, 12},
		{400, 100.0, PointDirection::CW, 2, 12},
		{500, 100.0, PointDirection::CW, 2, 12},
		{600, 100.0, PointDirection::CW, 2, 12}
	};

	return {nema17, nema17Reverse, nema23, stress};
}

QVector<ScenarioConfig> loadScenarios(QString *error)
{
	QFile file(scenarioStoragePath());
	if (!file.exists()) {
		return defaultScenarios();
	}

	if (!file.open(QIODevice::ReadOnly)) {
		if (error) {
			*error = file.errorString();
		}
		return defaultScenarios();
	}

	QJsonParseError parseError;
	const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
		if (error) {
			*error = parseError.errorString();
		}
		return defaultScenarios();
	}

	QVector<ScenarioConfig> scenarios;
	for (const QJsonValue &value : doc.array()) {
		if (value.isObject()) {
			ScenarioConfig scenario = scenarioFromJson(value.toObject());
			if (!scenario.name.isEmpty()) {
				scenarios.append(scenario);
			}
		}
	}

	if (scenarios.isEmpty()) {
		return defaultScenarios();
	}
	return scenarios;
}

bool saveScenarios(const QVector<ScenarioConfig> &scenarios, QString *error)
{
	QJsonArray array;
	for (const ScenarioConfig &scenario : scenarios) {
		array.append(scenarioToJson(scenario));
	}

	QFile file(scenarioStoragePath());
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		if (error) {
			*error = file.errorString();
		}
		return false;
	}

	file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
	return true;
}

QVector<EngineProfile> defaultEngineProfiles()
{
	EngineProfile generic;
	generic.name = "Двигатель по умолчанию";
	generic.torqueCurve = {
		{100, 0.10},
		{500, 0.08},
		{1000, 0.06},
		{1500, 0.04},
		{2000, 0.03}
	};
	return {generic};
}

QVector<EngineProfile> loadEngineProfiles(QString *error)
{
	QFile file(engineProfilesStoragePath());
	if (!file.exists()) {
		return defaultEngineProfiles();
	}

	if (!file.open(QIODevice::ReadOnly)) {
		if (error) {
			*error = file.errorString();
		}
		return defaultEngineProfiles();
	}

	QJsonParseError parseError;
	const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
		if (error) {
			*error = parseError.errorString();
		}
		return defaultEngineProfiles();
	}

	QVector<EngineProfile> profiles;
	for (const QJsonValue &value : doc.array()) {
		if (value.isObject()) {
			EngineProfile profile = engineProfileFromJson(value.toObject());
			if (!profile.name.isEmpty()) {
				profiles.append(profile);
			}
		}
	}

	if (profiles.isEmpty()) {
		return defaultEngineProfiles();
	}
	return profiles;
}

bool saveEngineProfiles(const QVector<EngineProfile> &profiles, QString *error)
{
	QJsonArray array;
	for (const EngineProfile &profile : profiles) {
		array.append(engineProfileToJson(profile));
	}

	QFile file(engineProfilesStoragePath());
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		if (error) {
			*error = file.errorString();
		}
		return false;
	}

	file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
	return true;
}