// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "sector.h"
#include "common/coordinates.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace scopebridge::vrc {

void EsToVrc::convertInfo() {
    QStringList values;
    for (const auto &line : input.value("INFO")) {
        const QString content = splitComment(line).first.trimmed();
        if (!content.isEmpty()) values << content;
    }
    const QStringList defaults = {"ScopeBridge VRC sector", "OBS", "ZZZZ", "N000.00.00.000", "E000.00.00.000", "60", "60", "0", "1"};
    if (!values.isEmpty() && values.size() < 9) warnings << QString("[INFO] has %1 of 9 lines; missing lines use defaults.").arg(values.size());
    for (int i = 0; i < defaults.size(); ++i) {
        QString value = i < values.size() ? values.at(i) : defaults.at(i);
        if (i == 3 || i == 4) {
            NavPoint p; double v = 0;
            if (parseDms(value, i == 3, v)) value = dms(v, i == 3);
            else if (resolve(value, value, p)) value = dms(i == 3 ? p.lat : p.lon, i == 3);
        }
        output["INFO"] << vrcAscii(value, true);
    }
}

void EsToVrc::convertNavigation(const QString &section) {
    const int index = section == "FIXES" ? 1 : section == "RUNWAY" ? 4 : 2;
    for (const auto &line : input.value(section)) {
        const auto [content, note] = splitComment(line);
        const QStringList t = tokens(content);
        if (t.isEmpty()) { comment(section, note); continue; }
        NavPoint p, q;
        const bool runway = section == "RUNWAY";
        if (t.size() < index + (runway ? 4 : 2) || !resolve(t[index], t[index + 1], p)
            || (runway && !resolve(t[index + 2], t[index + 3], q))) {
            noteMissing(t); ++dropped; continue;
        }
        QStringList fields = t.mid(0, index);
        if (runway) { fields[0] = fields[0].leftJustified(3); fields[1] = fields[1].leftJustified(3); }
        fields << text(p);
        if (runway) fields << text(q);
        fields << t.mid(index + (runway ? 4 : 2));
        if (section == "AIRPORT" && t.size() < 5) fields << "D";   // VRC expects an airspace class
        output[section] << vrcAscii(fields.join(' '), true) + trailing(note);
    }
}

void EsToVrc::convertLines(const QString &section) {
    const bool geo = section == "GEO", artcc = section.startsWith("ARTCC");
    QString current;
    for (const auto &line : input.value(section)) {
        const auto [content, note] = splitComment(line);
        const QStringList t = tokens(content);
        if (t.isEmpty()) { comment(section, note); continue; }
        Segment s;
        if (!segment(t, s)) { noteMissing(t); ++dropped; continue; }
        if (geo) {
            // VRC GEO lines carry no name; keep EuroScope's name as a group comment.
            if (!s.name.isEmpty() && s.name != current) { current = s.name; comment(section, current); }
            output[section] << text(s.a) + " " + text(s.b) + (s.color.isEmpty() ? QString() : " " + color(s.color)) + trailing(note);
            continue;
        }
        if (!s.name.isEmpty()) current = vrcAscii(s.name, true).replace(' ', '_');
        const QString name = current.isEmpty() ? (artcc ? "ARTCC" : "AIRWAY") : current;
        // VRC colors boundaries and airways itself; EuroScope colors are dropped.
        output[section] << name.leftJustified(13) + " " + text(s.a) + " " + text(s.b) + trailing(note);
    }
}

void EsToVrc::convertDiagrams(const QString &section) {
    QString current;
    bool pending = false;
    for (const auto &line : input.value(section)) {
        const auto [content, note] = splitComment(line);
        const QStringList t = tokens(content);
        if (t.isEmpty()) { comment(section, note); continue; }
        Segment s;
        if (!segment(t, s)) {
            // EuroScope allows a diagram name on a line of its own.
            if (!content.at(0).isSpace() && t.size() < 4 && std::none_of(t.cbegin(), t.cend(), isDms)) {
                current = vrcAscii(t.join(' '), true); pending = true;
            } else { noteMissing(t); ++dropped; }
            continue;
        }
        if (!s.name.isEmpty()) { current = vrcAscii(s.name, true); pending = true; }
        QString prefix(26, ' ');
        if (pending) {
            // VRC reads the diagram name from the first 26 columns.
            QString name = current.isEmpty() ? QString("UNNAMED") : current;
            if (name.size() > 25) { name.truncate(25); truncatedNames = true; }
            prefix = name.leftJustified(26);
            pending = false;
        }
        QStringList points;
        for (const int i : {0, 2}) {
            const NavPoint &p = i == 0 ? s.a : s.b;
            if (isDms(s.raw[i])) points << dms(p.lat, true).leftJustified(14) + " " + dms(p.lon, false).leftJustified(14);
            else points << s.raw[i].toUpper().leftJustified(14) + " " + s.raw[i + 1].toUpper().leftJustified(14);
        }
        QString out = prefix + points.join(' ');
        while (out.endsWith(' ')) out.chop(1);
        if (!s.color.isEmpty()) out += " " + color(s.color);
        output[section] << out + trailing(note);
    }
}

void EsToVrc::convertRegions() {
    QString pendingColor;
    for (const auto &line : input.value("REGIONS")) {
        const auto [content, note] = splitComment(line);
        const QStringList t = tokens(content);
        if (t.isEmpty()) { comment("REGIONS", note); continue; }
        if (t.first().compare("REGIONNAME", Qt::CaseInsensitive) == 0) { comment("REGIONS", t.mid(1).join(' ')); continue; }
        NavPoint p;
        if (t.size() >= 3) {
            pendingColor = color(t[0]);
            if (!resolve(t[1], t[2], p)) { noteMissing(t); ++dropped; continue; }
        } else if (t.size() != 2 || !resolve(t[0], t[1], p)) { noteMissing(t); ++dropped; continue; }
        if (!pendingColor.isEmpty()) { output["REGIONS"] << pendingColor.leftJustified(9) + " " + text(p); pendingColor.clear(); }
        else output["REGIONS"] << QString(10, ' ') + text(p);
    }
}

void EsToVrc::convertLabels() {
    static const QRegularExpression label("^\\s*\"([^\"]*)\"\\s*(.*)$");
    for (const auto &line : input.value("LABELS")) {
        const auto [content, note] = splitComment(line);
        if (content.trimmed().isEmpty()) { comment("LABELS", note); continue; }
        const auto m = label.match(content);
        const QStringList t = tokens(m.captured(2));
        NavPoint p;
        if (!m.hasMatch() || t.size() < 2 || !resolve(t[0], t[1], p)) { noteMissing(t); ++dropped; continue; }
        output["LABELS"] << QString("\"%1\" %2 %3").arg(vrcAscii(m.captured(1), true), text(p), color(t.size() >= 3 ? t[2] : "WHITE"))
                            + trailing(note);
    }
}

void EsToVrc::convert() {
    convertInfo();
    for (const QString &section : {"VOR", "NDB", "AIRPORT", "RUNWAY", "FIXES"}) convertNavigation(section);
    for (const QString &section : {"ARTCC", "ARTCC HIGH", "ARTCC LOW", "LOW AIRWAY", "HIGH AIRWAY", "GEO"}) convertLines(section);
    convertDiagrams("SID"); convertDiagrams("STAR");
    convertRegions(); convertLabels();
}

// .ese: FREETEXT becomes LABELS, SECTORLINE/CIRCLE_SECTORLINE become
// ARTCC LOW boundaries and POSITIONS is written as a VRC .pof file.
void EsToVrc::loadExtension(const QString &source, const VrcOptions &options) {
    QString section, lineId, group;
    QList<NavPoint> line;
    auto flush = [&] {
        const QString name = "ESE_" + vrcAscii(lineId, true).replace(' ', '_');
        for (int i = 1; i < line.size(); ++i)
            output["ARTCC LOW"] << name.leftJustified(13) + " " + text(line.at(i - 1)) + " " + text(line.at(i));
        line.clear();
    };
    for (QString raw : source.split('\n')) {
        raw.remove('\r');
        const QString clean = raw.trimmed();
        if (clean.startsWith('[') && clean.indexOf(']') > 1) {
            flush(); lineId.clear();
            section = clean.mid(1, clean.indexOf(']') - 1).trimmed().toUpper();
            continue;
        }
        if (clean.isEmpty() || clean.startsWith(';')) continue;
        const QStringList parts = clean.split(':');
        NavPoint p;
        if (section == "FREETEXT" && options.freetext) {
            if (parts.size() < 4 || !resolve(parts[0].trimmed(), parts[1].trimmed(), p)) { ++dropped; continue; }
            if (parts[2] != group) { group = parts[2]; comment("LABELS", "FREETEXT " + group); }
            if (!defineName.contains("freetext-c")) addDefine("FREETEXT-C", "12632256");
            const QString textValue = vrcAscii(parts.mid(3).join(':'), true).remove('"');
            output["LABELS"] << QString("\"%1\" %2 FREETEXT-C").arg(textValue, text(p));
        } else if (section == "POSITIONS" && options.positions) {
            positions << vrcAscii(clean, true);
        } else if (section == "AIRSPACE" && options.sectorLines) {
            const QString key = parts[0].trimmed().toUpper();
            if (key == "SECTORLINE") { flush(); lineId = parts.value(1).trimmed(); }
            else if (key == "COORD" && !lineId.isEmpty()) {
                if (resolve(parts.value(1).trimmed(), parts.value(2).trimmed(), p)) line << p; else ++dropped;
            } else if (key == "CIRCLE_SECTORLINE") {
                flush(); lineId = parts.value(1).trimmed();
                NavPoint c; bool ok = false; double radius = 0;
                if (parts.size() >= 5 && resolve(parts[2].trimmed(), parts[3].trimmed(), c)) radius = parts[4].toDouble(&ok);
                else if (parts.size() >= 4 && resolve(parts[2].trimmed(), parts[2].trimmed(), c)) radius = parts[3].toDouble(&ok);
                if (ok && radius > 0) {
                    const double scale = std::max(0.01, std::cos(c.lat * 3.141592653589793 / 180.0));
                    for (int k = 0; k <= 72; ++k) {
                        const double angle = k * 2 * 3.141592653589793 / 72;
                        line << NavPoint{c.lat + radius / 60.0 * std::cos(angle), c.lon + radius / 60.0 * std::sin(angle) / scale};
                    }
                } else ++dropped;
                flush(); lineId.clear();
            } else if (key == "SECTOR") { flush(); lineId.clear(); }
        }
    }
    flush();
}

} // namespace scopebridge::vrc
