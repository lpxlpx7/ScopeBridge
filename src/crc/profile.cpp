// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "profile.h"
#include "common/files.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace scopebridge {

namespace {

QString readableMapName(QString raw, const QString &facility, int number) {
    if (raw.isEmpty() || QRegularExpression("^[0-9A-HJKMNP-TV-Z]{20,}$").match(raw).hasMatch())
        return facility + " Video Map " + QString::number(number);
    raw.replace('_', ' ');
    raw.replace(QRegularExpression("\\s+"), " ");
    raw = raw.trimmed();
    // CRC's ERAM labels often prepend the facility/group and a filter slot.
    raw.remove(QRegularExpression("^[A-Za-z0-9]+\\s+[A-Za-z0-9]+\\s+F\\d+B\\d+\\s+", QRegularExpression::CaseInsensitiveOption));
    if (raw.isEmpty()) return facility + " Video Map " + QString::number(number);
    // The panel is narrow; keep the meaningful suffix (usually the chart
    // name) instead of a repeated facility prefix.
    if (raw.size() > 20 && raw.startsWith(facility + " ", Qt::CaseInsensitive)) raw = raw.mid(facility.size() + 1);
    return raw;
}

void facilities(const QJsonObject &f, QHash<QString, QJsonObject> &byId,
                QHash<QString, QString> &positions, QHash<QString, QString> &parents,
                const QString &parent = {}) {
    const QString id = f.value("id").toString();
    if (!id.isEmpty()) byId.insert(id, f);
    if (!parent.isEmpty()) parents.insert(id, parent);
    for (const auto &p : f.value("positions").toArray()) {
        const QString position = p.toObject().value("id").toString();
        if (!position.isEmpty()) positions.insert(position, id);
    }
    for (const auto &child : f.value("childFacilities").toArray())
        facilities(child.toObject(), byId, positions, parents, id);
}

QJsonObject activeDisplay(const QJsonObject &profile) {
    const auto windows = profile.value("DisplayWindowSettings").toArray();
    for (const auto &w : windows) {
        const auto window = w.toObject();
        if (window.value("WindowSettings").toObject().value("IsVisible").toBool(true)) {
            const auto displays = window.value("DisplaySettings").toArray();
            const auto selected = window.value("SelectedDisplayId").toString();
            for (const auto &d : displays)
                if (!selected.isEmpty() && d.toObject().value("Id").toString() == selected) return d.toObject();
            for (const auto &d : displays)
                if (!d.toObject().value("PositionId").toString().isEmpty() ||
                    !d.toObject().value("ActiveGeoMap").toString().isEmpty()) return d.toObject();
            if (!displays.isEmpty()) return displays.first().toObject();
        }
    }
    return {};
}

QString mapPath(const QString &root, const QString &artcc, const QString &id) {
    const QString nested = QDir(root).filePath(artcc + "/" + id + ".geojson");
    return QFileInfo::exists(nested) ? nested : QDir(root).filePath(id + ".geojson");
}

} // namespace

QList<ProfileEntry> scanProfiles(const QString &path, QStringList &errors) {
    const QDir directory(path);
    if (!directory.exists()) throw QString("Profiles directory does not exist: %1").arg(path);
    QList<ProfileEntry> entries;
    for (const auto &file : directory.entryInfoList({"*.json"}, QDir::Files | QDir::Readable, QDir::Name)) {
        try {
            const auto data = json(file.absoluteFilePath());
            const QString name = data.value("Name").toString().trimmed();
            if (name.isEmpty()) { errors << file.fileName() + ": missing Name"; continue; }
            entries << ProfileEntry{name, data.value("ArtccId").toString(), file.absoluteFilePath()};
        } catch (const QString &e) { errors << e; }
    }
    std::sort(entries.begin(), entries.end(), [](const ProfileEntry &a, const ProfileEntry &b) {
        const int compared = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        return compared == 0 ? a.path < b.path : compared < 0;
    });
    return entries;
}

QString artccFile(const QString &profileFile, const QString &maps, const QString &artcc) {
    const QDir profileDir = QFileInfo(profileFile).dir();
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    const QStringList candidates = {
        profileDir.filePath("../ARTCCs/" + artcc + ".json"),
        QDir(maps).filePath("../ARTCCs/" + artcc + ".json"),
        QDir(maps).filePath("../../ARTCCs/" + artcc + ".json"),
        QDir(local).filePath("CRC/ARTCCs/" + artcc + ".json")
    };
    for (const auto &path : candidates) if (QFileInfo::exists(path)) return path;
    throw QString("Facility data for %1 was not found. Keep CRC/ARTCCs next to CRC/Profiles and CRC/VideoMaps, or install CRC locally.").arg(artcc);
}

Profile inspect(const QString &file, const QString &mapRoot) {
    const auto data = json(file);
    Profile p;
    p.path = file; p.name = data.value("Name").toString(QFileInfo(file).baseName());
    p.artcc = data.value("ArtccId").toString();
    if (p.artcc.isEmpty()) throw QString("Profile has no ArtccId: %1").arg(file);
    const auto root = json(artccFile(file, mapRoot, p.artcc)).value("facility").toObject();
    QHash<QString, QJsonObject> byId;
    QHash<QString, QString> positions;
    QHash<QString, QString> parents;
    facilities(root, byId, positions, parents);
    p.view = activeDisplay(data);
    if (p.view.isEmpty()) p.warnings << "No visible CRC display was found.";
    p.facility = positions.value(p.view.value("PositionId").toString(), p.view.value("FacilityId").toString());
    p.display = p.view.value("$type").toString().section('.', -1).section(',', 0, 0);
    QStringList ids;
    QStringList geoGroupIds;
    const QString geo = p.view.value("ActiveGeoMap").toString();
    if (!geo.isEmpty()) {
        bool matched = false;
        for (const auto &entry : root.value("eramConfiguration").toObject().value("geoMaps").toArray()) {
            const auto group = entry.toObject();
            if (group.value("name").toString() == geo) {
                matched = true;
                for (const auto &id : group.value("videoMapIds").toArray()) geoGroupIds << id.toString();
                break;
            }
        }
        const auto filter = p.view.value("MapFilters").toString();
        const auto re = QRegularExpression("\\bMap(\\d+)\\b", QRegularExpression::CaseInsensitiveOption);
        auto matches = re.globalMatch(filter);
        QSet<int> activeFilters;
        while (matches.hasNext()) {
            activeFilters.insert(matches.next().captured(1).toInt());
        }
        if (!matched || geoGroupIds.isEmpty()) p.warnings << "Active ERAM geo group was not found or is empty: " + geo;
        // ERAM MapFilters refer to feature 'filters' numbers, not the position
        // in geoMaps.videoMapIds (ZLA has Map11 with only one videoMapId).
        for (const auto &id : geoGroupIds) {
            const QString path = mapPath(mapRoot, p.artcc, id);
            if (!QFileInfo::exists(path)) continue;
            const auto features = json(path).value("features").toArray();
            bool enabled = false;
            for (const auto &feature : features) {
                for (const auto &number : feature.toObject().value("properties").toObject().value("filters").toArray())
                    if (activeFilters.contains(number.toInt())) { enabled = true; break; }
                if (enabled) break;
            }
            if (enabled) ids << id;
        }
    } else if (p.view.value("$type").toString().contains("Stars", Qt::CaseInsensitive)) {
        auto list = byId.value(p.facility).value("starsConfiguration").toObject().value("videoMapIds").toArray();
        QString ancestor = p.facility;
        while (list.isEmpty() && parents.contains(ancestor)) {
            ancestor = parents.value(ancestor);
            list = byId.value(ancestor).value("starsConfiguration").toObject().value("videoMapIds").toArray();
        }
        const auto selected = p.view.value("CurrentPrefSet").toObject().value("SelectedVideoMapIds").toArray();
        for (const auto &number : selected) {
            const int index = number.toInt(-1) - 1;
            if (index >= 0 && index < list.size()) ids << list.at(index).toString();
            else p.warnings << QString("STARS map number %1 is out of range.").arg(number.toInt());
        }
        if (ids.isEmpty() && !list.isEmpty()) {
            // Stale or empty selections must not silently turn every map on.
            p.warnings << "No saved STARS map resolves; available maps will start hidden (" + ancestor + ").";
        }
        if (ids.isEmpty()) {
            const auto f = byId.value(p.facility);
            const QString cab = f.value("towerCabConfiguration").toObject().value("videoMapId").toString();
            if (!cab.isEmpty()) {
                p.warnings << "No STARS maps configured; " + p.facility + " tower-cab map is available but starts hidden.";
            }
        }
    } else {
        const auto f = byId.value(p.facility);
        const QString type = p.view.value("$type").toString();
        const QString saidMap = f.value("saidConfiguration").toObject()
                                    .value("saabConfiguration").toObject().value("videoMapId").toString();
        if (type.contains("SaabSaid", Qt::CaseInsensitive)) {
            if (!saidMap.isEmpty()) ids << saidMap;
        } else {
            const QString key = type.contains("Asdex", Qt::CaseInsensitive) ? "asdexConfiguration" : "towerCabConfiguration";
            const auto id = f.value(key).toObject().value("videoMapId").toString();
            if (!id.isEmpty()) ids << id;
            // Some CRC ASDEX displays (e.g. ZOA/SMF) use a Saab SAID map instead.
            if (ids.isEmpty() && type.contains("Asdex", Qt::CaseInsensitive) && !saidMap.isEmpty()) ids << saidMap;
        }
        if (ids.isEmpty()) p.warnings << "No video map is configured for this display.";
    }
    ids.removeDuplicates();
    QStringList offered = ids;
    const QString starsType = p.view.value("$type").toString();
    if (starsType.contains("Stars", Qt::CaseInsensitive)) {
        auto facility = p.facility;
        auto available = byId.value(facility).value("starsConfiguration").toObject().value("videoMapIds").toArray();
        while (available.isEmpty() && parents.contains(facility)) {
            facility = parents.value(facility);
            available = byId.value(facility).value("starsConfiguration").toObject().value("videoMapIds").toArray();
        }
        for (const auto &id : available) if (!id.toString().isEmpty()) offered << id.toString();
    } else if (!p.view.value("ActiveGeoMap").toString().isEmpty()) {
        offered << geoGroupIds;
    } else {
        const auto f = byId.value(p.facility);
        for (const QString &id : {f.value("towerCabConfiguration").toObject().value("videoMapId").toString(),
                                 f.value("asdexConfiguration").toObject().value("videoMapId").toString(),
                                 f.value("saidConfiguration").toObject().value("saabConfiguration").toObject().value("videoMapId").toString()})
            if (!id.isEmpty()) offered << id;
    }
    offered.removeDuplicates();
    const QSet<QString> selected(ids.cbegin(), ids.cend());
    for (const auto &id : offered) {
        if (id.isEmpty()) continue;
        const QString path = mapPath(mapRoot, p.artcc, id);
        if (!QFileInfo::exists(path)) { if (selected.contains(id)) p.warnings << "Missing map: " + path; continue; }
        const auto data = json(path);
        p.maps << Map{id, readableMapName(data.value("name").toString(), p.facility.isEmpty() ? p.artcc : p.facility,
                                           offered.indexOf(id) + 1), path, selected.contains(id)};
    }
    return p;
}

} // namespace scopebridge
