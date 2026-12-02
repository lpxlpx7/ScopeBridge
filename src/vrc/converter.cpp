// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "converter.h"
#include "sector.h"
#include "common/files.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
#include <algorithm>

namespace scopebridge {

namespace {

QString readSectorText(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) throw QString("Cannot read %1: %2").arg(path, f.errorString());
    const QByteArray bytes = f.readAll();
    if (bytes.startsWith("\xEF\xBB\xBF")) return QString::fromUtf8(bytes.mid(3));
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8.decode(bytes);
    // Only ASCII survives into the VRC file, so a legacy code page does not
    // need to be identified; Latin-1 keeps every byte at a single character.
    return utf8.hasError() ? QString::fromLatin1(bytes) : text;
}

} // namespace

// VRC reads the classic SCT2 layout. EuroScope extends it with named GEO
// lines, REGIONNAME headers, inline numeric colors, fix-name coordinates in
// any section, UTF-8 text and the separate .ese file; all of those are
// normalized here so VRC can load the result.
VrcResult esToVrc(const QString &sectorPath, const QString &extensionPath,
                  const QString &destination, const VrcOptions &options) {
    if (sectorPath.trimmed().isEmpty()) throw QString("Choose a EuroScope .sct file first.");
    if (!QFileInfo(sectorPath).isFile()) throw QString("EuroScope sector was not found: %1").arg(sectorPath);
    if (!extensionPath.trimmed().isEmpty() && !QFileInfo(extensionPath).isFile())
        throw QString("EuroScope extension (.ese) was not found: %1").arg(extensionPath);
    if (destination.trimmed().isEmpty()) throw QString("Choose an output folder for the VRC sector.");
    vrc::EsToVrc converter;
    converter.load(readSectorText(sectorPath));
    converter.convert();
    if (!extensionPath.trimmed().isEmpty()) converter.loadExtension(readSectorText(extensionPath), options);
    if (!QDir().mkpath(destination)) throw QString("Cannot create %1").arg(destination);
    VrcResult result;
    const QString stem = safe(QFileInfo(sectorPath).completeBaseName());
    result.sector = QDir(destination).absoluteFilePath(stem + ".sct2");
    for (const QString &input : {sectorPath, extensionPath})
        if (!input.isEmpty() && QFileInfo(input).absoluteFilePath().compare(result.sector, Qt::CaseInsensitive) == 0)
            throw QString("The output would overwrite the source file. Choose a different output folder.");
    write(result.sector, converter.render(QFileInfo(sectorPath).fileName()));
    if (!converter.positions.isEmpty()) {
        result.pof = QDir(destination).absoluteFilePath(stem + ".pof");
        write(result.pof, "; VRC positions converted from " + vrc::vrcAscii(QFileInfo(extensionPath).fileName(), true)
                              + " by ScopeBridge\r\n" + converter.positions.join("\r\n") + "\r\n");
    }
    for (const auto &section : vrc::vrcSections) {
        const auto lines = converter.output.value(section);
        const int count = std::count_if(lines.cbegin(), lines.cend(), [](const QString &l) { return !l.startsWith(';'); });
        if (count && section != "INFO") result.summary << QString("[%1] %2").arg(section).arg(count);
    }
    if (!converter.positions.isEmpty()) result.summary << QString("POF positions %1").arg(converter.positions.size());
    result.warnings = converter.warnings;
    if (converter.dropped) result.warnings << QString("%1 line(s) could not be converted and were skipped.").arg(converter.dropped);
    if (!converter.missingNames.isEmpty()) {
        QStringList names(converter.missingNames.cbegin(), converter.missingNames.cend());
        names.sort();
        result.warnings << "Unresolved fix/navaid names: " + vrc::vrcAscii(names.mid(0, 15).join(", "), true)
                               + (names.size() > 15 ? QString(" (+%1 more)").arg(names.size() - 15) : QString());
    }
    if (!converter.undefinedColors.isEmpty()) {
        QStringList names(converter.undefinedColors.cbegin(), converter.undefinedColors.cend());
        names.sort();
        result.warnings << "Undefined colors were defined as white: " + vrc::vrcAscii(names.join(", "), true);
    }
    if (converter.truncatedNames) result.warnings << "Some SID/STAR names were longer than 25 characters and were truncated for VRC.";
    if (!converter.unknownSections.isEmpty()) {
        converter.unknownSections.removeDuplicates();
        result.warnings << "Sections not supported by VRC were skipped: " + vrc::vrcAscii(converter.unknownSections.join(", "), true);
    }
    return result;
}

} // namespace scopebridge
