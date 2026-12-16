// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "profilefiles.h"
#include "common/files.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <cmath>

namespace scopebridge::vatsys {

QString esc(const QString &text) { return text.toHtmlEscaped(); }

QString readText(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QByteArray bytes = f.readAll();
    if (bytes.startsWith("\xEF\xBB\xBF")) bytes.remove(0, 3);
    return QString::fromUtf8(bytes);
}

QString frequency(const QString &value) {
    bool ok = false;
    const double f = value.toDouble(&ok);
    return ok ? QString::number(f, 'f', 3) : QString("199.998");
}

QString templateName(const QString &templateDir) {
    static const QRegularExpression nameAttribute("<Profile\\b[^>]*?\\sName=\"([^\"]*)\"");
    return nameAttribute.match(readText(QDir(templateDir).filePath("Profile.xml"))).captured(1);
}

QStringList templateColours(const QString &templateDir) {
    static const QRegularExpression colourName("<Name>([^<]+)</Name>");
    QStringList colours;
    for (auto it = colourName.globalMatch(readText(QDir(templateDir).filePath("Colours.xml"))); it.hasNext();)
        colours << it.next().captured(1).trimmed();
    return colours;
}

QString airacCycle(const QDate &date) {
    // Cycle 2001 became effective on 2 January 2020; a cycle lasts 28 days.
    const QDate reference(2020, 1, 2);
    const auto cycleOf = [&](const QDate &d) { return qint64(std::floor(reference.daysTo(d) / 28.0)); };
    const qint64 n = cycleOf(date);
    const int year = reference.addDays(n * 28).year();
    const qint64 first = qint64(std::ceil(reference.daysTo(QDate(year, 1, 1)) / 28.0));
    return QString("%1%2").arg(year % 100, 2, 10, QChar('0')).arg(int(n - first + 1), 2, 10, QChar('0'));
}

QString checkOutput(const QString &templateDir, const QString &destination) {
    if (templateDir.trimmed().isEmpty() || !QFileInfo(templateDir).isDir())
        throw QString("Choose an existing vatSys profile folder as the template.");
    if (destination.trimmed().isEmpty()) throw QString("Choose an output folder for the vatSys profile.");
    const QString target = QFileInfo(destination).absoluteFilePath();
    if (target.compare(QFileInfo(templateDir).absoluteFilePath(), Qt::CaseInsensitive) == 0)
        throw QString("The output folder is the template profile. Choose a different output folder.");
    const QDir dir(target);
    if (dir.exists() && !dir.isEmpty() && !QFileInfo::exists(dir.filePath(kMarker)))
        throw QString("%1 already exists and was not created by ScopeBridge. Choose an empty or new folder.").arg(target);
    return target;
}

void resetOutput(const QString &target, const QString &source) {
    // A previous ScopeBridge output is regenerated. Plugins are never part of a converted profile, so a
    // Plugins folder that an older version copied there is removed as well.
    const QDir dir(target);
    if (dir.exists(kMarker)) {
        QDir(dir.filePath("Maps")).removeRecursively();
        QDir(dir.filePath("Plugins")).removeRecursively();
    }
    if (!QDir().mkpath(target)) throw QString("Cannot create %1").arg(target);
    scopebridge::write(dir.filePath(kMarker), "Created by ScopeBridge from " + source + "\n");
}

const QStringList &systemTemplateFiles() {
    static const QStringList files = {"ATIS.xml", "CPDLC.xml", "Colours.xml", "Labels.xml", "MET.xml", "Performance.xml",
                                      "SSRAssignment.xml", "Strips.xml", "Tracks.xml"};
    return files;
}

int copyTemplateFiles(const QString &templateDir, const QString &target, const QStringList &files, QStringList &warnings) {
    int copied = 0;
    for (const auto &name : files) {
        const QString source = QDir(templateDir).filePath(name);
        if (!QFileInfo::exists(source)) { warnings << "The template has no " + name + "; vatSys may use its defaults."; continue; }
        const QString file = QDir(target).filePath(name);
        QFile::remove(file);
        if (!QFile::copy(source, file)) throw QString("Cannot copy %1").arg(source);
        ++copied;
    }
    return copied;
}

void writeProfileXml(const QString &templateDir, const QString &target, const QString &name, const QString &airac) {
    const QString templateProfile = readText(QDir(templateDir).filePath("Profile.xml"));
    static const QRegularExpression servers("<Servers>.*</Servers>", QRegularExpression::DotMatchesEverythingOption);
    const auto serverMatch = servers.match(templateProfile);
    const QStringList lines{kHead,
        QString("<Profile Name=\"%1\" FullName=\"%2\">").arg(esc(name), esc(QFileInfo(target).fileName())),
        QString("\t<Version AIRAC=\"%1\" Revision=\"ScopeBridge\" PublishDate=\"%2\" />")
            .arg(airac, QDate::currentDate().toString("yyyyMMdd")),
        "\t" + (serverMatch.hasMatch() ? serverMatch.captured(0)
                                       : QString("<Servers>\n\t\t<VATSIMStatus url=\"https://status.vatsim.net/\" />\n\t</Servers>")),
        "</Profile>"};
    scopebridge::write(QDir(target).filePath("Profile.xml"), lines.join('\n') + '\n');
}

void writeMisc(const QString &templateDir, const QString &target, const QStringList &groundAirports) {
    const QString airportList = groundAirports.join(',');
    QString misc = readText(QDir(templateDir).filePath("Misc.xml"));
    static const QRegularExpression filter("<FilterGroundTracks>[^<]*</FilterGroundTracks>");
    if (misc.isEmpty())
        misc = kHead + "\n<Misc>\n  <RVSMBand Lower=\"29100\" Upper=\"41100\" />\n  <Transition Altitude=\"9800\" />\n"
                       "  <FilterGroundTracks>" + airportList + "</FilterGroundTracks>\n</Misc>\n";
    else if (misc.contains(filter)) misc.replace(filter, "<FilterGroundTracks>" + airportList + "</FilterGroundTracks>");
    else misc.replace("</Misc>", "  <FilterGroundTracks>" + airportList + "</FilterGroundTracks>\n</Misc>");
    scopebridge::write(QDir(target).filePath("Misc.xml"), misc);
}

void writeDem(const QString &templateDir, const QString &target, const QList<Box> &boxes) {
    static const QRegularExpression url("DownloadURL=\"([^\"]*)\"");
    const QString download = url.match(readText(QDir(templateDir).filePath("DEM.xml"))).captured(1);
    QStringList tiles;     // 10-degree tiles named by their north-west corner
    for (const auto &box : boxes)
        if (box.valid())
            for (int lon = int(std::floor(box.minLon / 10)) * 10; lon <= box.maxLon; lon += 10)
                for (int lat = int(std::ceil(box.minLat / 10)) * 10; lat - 10 < box.maxLat; lat += 10)
                    tiles << QString("%1%2%3%4").arg(lon < 0 ? 'w' : 'e').arg(std::abs(lon), 3, 10, QChar('0'))
                                 .arg(lat < 0 ? 's' : 'n').arg(std::abs(lat), 2, 10, QChar('0'));
    tiles.removeDuplicates();
    const QStringList lines{kHead, QString("<DEM DownloadURL=\"%1\">").arg(esc(download)),
                            "  <RequiredDataRegions>" + tiles.join(',') + "</RequiredDataRegions>", "</DEM>"};
    scopebridge::write(QDir(target).filePath("DEM.xml"), lines.join('\n') + '\n');
}

} // namespace scopebridge::vatsys
