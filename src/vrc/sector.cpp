// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "sector.h"
#include "common/coordinates.h"

#include <QRegularExpression>

namespace scopebridge::vrc {

const QStringList vrcSections = {"INFO", "VOR", "NDB", "AIRPORT", "RUNWAY", "FIXES", "ARTCC", "ARTCC HIGH", "ARTCC LOW",
                                 "SID", "STAR", "LOW AIRWAY", "HIGH AIRWAY", "GEO", "REGIONS", "LABELS"};

// VRC reads sector files as ANSI. Non-ASCII text is replaced in data and
// dropped from comments.
QString vrcAscii(const QString &text, bool replace) {
    QString out; out.reserve(text.size());
    for (const QChar c : text) {
        if (c == '\t') out += ' ';
        else if (c.unicode() >= 32 && c.unicode() < 127) out += c;
        else if (replace) out += '?';
    }
    return out;
}

QPair<QString, QString> splitComment(const QString &line) {
    bool quoted = false;
    for (int i = 0; i < line.size(); ++i) {
        if (line.at(i) == '"') quoted = !quoted;
        else if (line.at(i) == ';' && !quoted) return {line.left(i), line.mid(i + 1)};
    }
    return {line, {}};
}

QStringList tokens(const QString &text) {
    static const QRegularExpression space("\\s+");
    return text.split(space, Qt::SkipEmptyParts);
}

QString EsToVrc::text(const NavPoint &p) { return dms(p.lat, true) + " " + dms(p.lon, false); }

const QHash<QString, QString> &EsToVrc::standardColors() {
    static const QHash<QString, QString> colors = {
        {"aqua", "16776960"}, {"black", "0"}, {"blue", "16711680"}, {"fuchsia", "16711935"},
        {"gray", "8421504"}, {"green", "32768"}, {"lime", "65280"}, {"maroon", "128"},
        {"navy", "8388608"}, {"olive", "32896"}, {"purple", "8388736"}, {"red", "255"},
        {"silver", "12632256"}, {"teal", "8421376"}, {"white", "16777215"}, {"yellow", "65535"}};
    return colors;
}

bool EsToVrc::numeric(const QString &t) { static const QRegularExpression re("^\\d+$"); return re.match(t).hasMatch(); }

void EsToVrc::addDefine(const QString &name, const QString &value) {
    const QString key = name.toLower();
    if (!defineName.contains(key)) defineOrder << key;
    defineName.insert(key, name); defineValue.insert(key, value);
}

bool EsToVrc::isColor(const QString &t) const {
    const QString key = t.toLower();
    return defineName.contains(key) || numeric(t) || standardColors().contains(key);
}

// Returns a #define name VRC understands, creating one when EuroScope
// used a raw number or an undefined name.
QString EsToVrc::color(const QString &token) {
    const QString key = token.toLower();
    if (defineName.contains(key)) return defineName.value(key);
    if (numeric(token)) { addDefine("COLOR-" + token, token); return "COLOR-" + token; }
    if (standardColors().contains(key)) { addDefine(token.toUpper(), standardColors().value(key)); return token.toUpper(); }
    undefinedColors.insert(token);
    const QString name = vrcAscii(token, true);
    addDefine(name, "16777215");
    return name;
}

bool EsToVrc::resolve(const QString &latToken, const QString &lonToken, NavPoint &p) const {
    const bool latDms = isDms(latToken), lonDms = isDms(lonToken);
    if (latDms != lonDms) return false;
    if (latDms) return parseDms(latToken, true, p.lat) && parseDms(lonToken, false, p.lon);
    // EuroScope repeats a fix/navaid/airport name in both coordinate slots.
    if (latToken.compare(lonToken, Qt::CaseInsensitive) != 0) return false;
    const auto it = nav.constFind(latToken.toUpper());
    if (it == nav.cend()) return false;
    p = *it;
    return true;
}

void EsToVrc::noteMissing(const QStringList &t) {
    for (const auto &token : t.mid(qMax(0, t.size() - 5)))
        if (!isDms(token) && !nav.contains(token.toUpper()) && !isColor(token)) missingNames.insert(token);
}

// name? lat lon lat lon color? -- the name may contain spaces.
bool EsToVrc::segment(const QStringList &t, Segment &s) const {
    const bool colorFirst = t.size() >= 5 && !isDms(t.last()) && (isColor(t.last()) || !nav.contains(t.last().toUpper()));
    for (const int strip : colorFirst ? QList<int>{1, 0} : QList<int>{0, 1}) {
        if (strip && (t.size() < 5 || isDms(t.last()))) continue;
        const int n = t.size() - strip;
        if (n < 4) continue;
        NavPoint a, b;
        if (!resolve(t[n - 4], t[n - 3], a) || !resolve(t[n - 2], t[n - 1], b)) continue;
        s.name = t.mid(0, n - 4).join(' ');
        s.color = strip ? t.last() : QString();
        s.raw = t.mid(n - 4, 4); s.a = a; s.b = b;
        return true;
    }
    return false;
}

void EsToVrc::comment(const QString &section, const QString &note) {
    const QString clean = vrcAscii(note, false).trimmed();
    if (!clean.isEmpty()) output[section] << "; " + clean;
}

QString EsToVrc::trailing(const QString &note) {
    const QString clean = vrcAscii(note, false).trimmed();
    return clean.isEmpty() ? QString() : " ;" + clean;
}

void EsToVrc::load(const QString &source) {
    static const QRegularExpression define("^#define\\s+(\\S+)\\s+(\\S+)", QRegularExpression::CaseInsensitiveOption);
    QString section;
    bool started = false;
    for (QString line : source.split('\n')) {
        line.remove('\r');
        const QString clean = line.trimmed();
        if (clean.startsWith("#define", Qt::CaseInsensitive)) {
            const auto m = define.match(clean);
            const QString value = m.captured(2).section(';', 0, 0);
            if (m.hasMatch() && numeric(value)) addDefine(vrcAscii(m.captured(1), true), value);
            else warnings << "Ignored malformed color definition: " + vrcAscii(clean, true);
            continue;
        }
        if (clean.startsWith('[') && clean.indexOf(']') > 1) {
            QString name = clean.mid(1, clean.indexOf(']') - 1).trimmed().toUpper();
            name.replace(QRegularExpression("\\s+"), " ");
            section = vrcSections.contains(name) ? name : QString();
            if (section.isEmpty() && name != "DEFINE") unknownSections << name;
            started = true;
            continue;
        }
        if (!started) { if (clean.startsWith(';')) header << line; continue; }
        if (!section.isEmpty()) input[section] << line;
    }
    if (!input.contains("INFO")) warnings << "The source has no [INFO] section; default values were written.";
    for (const QPair<QString, int> &source : QList<QPair<QString, int>>{{"VOR", 2}, {"NDB", 2}, {"AIRPORT", 2}, {"FIXES", 1}}) {
        for (const auto &line : input.value(source.first)) {
            const QStringList t = tokens(splitComment(line).first);
            const int i = source.second;
            NavPoint p;
            if (t.size() >= i + 2 && parseDms(t[i], true, p.lat) && parseDms(t[i + 1], false, p.lon)
                && !nav.contains(t[0].toUpper()))
                nav.insert(t[0].toUpper(), p);
        }
    }
}

QString EsToVrc::render(const QString &sourceName) const {
    QStringList out{"; VRC sector converted from EuroScope by ScopeBridge " SCOPEBRIDGE_VERSION,
                    "; Source: " + vrcAscii(sourceName, true)};
    for (const auto &line : header) {
        const QString clean = vrcAscii(line, false).trimmed();
        if (clean.size() > 1) out << clean;
    }
    out << "";
    for (const auto &key : defineOrder) out << "#define " + defineName.value(key) + " " + defineValue.value(key);
    out << "";
    for (const auto &section : vrcSections) out << "[" + section + "]" << output.value(section) << "";
    return out.join("\r\n");
}

} // namespace scopebridge::vrc
