// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "crc/profile.h"
#include "euroscope/package.h"
#include "ui/window.h"
#include "vatsys/converter.h"
#include "vatsys/fromcrc.h"
#include "vrc/converter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>

int main(int argc, char **argv) {
    using namespace scopebridge;

    if (argc >= 3 && QString::fromLocal8Bit(argv[1]) == "--list-profiles") {
        QCoreApplication cli(argc, argv);
        try {
            QStringList errors;
            const auto entries = scanProfiles(QString::fromLocal8Bit(argv[2]), errors);
            for (const auto &entry : entries) QTextStream(stdout) << entry.name << "\t" << entry.artcc << "\n";
            for (const auto &error : errors) QTextStream(stderr) << error << "\n";
            return 0;
        } catch (const QString &e) { QTextStream(stderr) << e << "\n"; return 1; }
    }

    if (argc >= 4 && QString::fromLocal8Bit(argv[1]) == "--es-to-vrc") {
        QCoreApplication cli(argc, argv);
        try {
            const QString sector = QString::fromLocal8Bit(argv[2]);
            QString extension = argc >= 5 ? QString::fromLocal8Bit(argv[4]) : QString();
            if (extension.isEmpty()) {
                const QFileInfo info(sector);
                const QString sibling = info.dir().filePath(info.completeBaseName() + ".ese");
                if (QFileInfo::exists(sibling)) extension = sibling;
            }
            const auto result = esToVrc(sector, extension, QString::fromLocal8Bit(argv[3]));
            QTextStream(stdout) << result.sector << "\n" << (result.pof.isEmpty() ? QString() : result.pof + "\n")
                                << result.summary.join(", ") << "\n";
            for (const auto &warning : result.warnings) QTextStream(stdout) << "Warning: " << warning << "\n";
            return 0;
        } catch (const QString &error) {
            QTextStream(stderr) << error << "\n";
            return 1;
        }
    }

    if (argc >= 5 && QString::fromLocal8Bit(argv[1]) == "--es-to-vatsys") {
        QCoreApplication cli(argc, argv);
        try {
            const QString sector = QString::fromLocal8Bit(argv[2]);
            const QFileInfo info(sector);
            const QString extension = argc >= 6 ? QString::fromLocal8Bit(argv[5])
                                                : info.dir().filePath(info.completeBaseName() + ".ese");
            const auto result = esToVatsys(sector, extension, QString::fromLocal8Bit(argv[3]), QString::fromLocal8Bit(argv[4]));
            QTextStream(stdout) << result.profile << "\n" << result.summary.join("\n") << "\n";
            for (const auto &warning : result.warnings) QTextStream(stdout) << "Warning: " << warning << "\n";
            return 0;
        } catch (const QString &error) {
            QTextStream(stderr) << error << "\n";
            return 1;
        }
    }

    if (argc >= 5 && QString::fromLocal8Bit(argv[1]) == "--crc-to-vatsys") {
        QCoreApplication cli(argc, argv);
        try {
            CrcVatsysOptions options;
            QStringList args;
            for (int i = 2; i < argc; ++i) {
                const QString arg = QString::fromLocal8Bit(argv[i]);
                if (arg == "--all-maps") options.allMaps = true;
                else if (arg == "--no-navdata") options.navdata = false;
                else args << arg;
            }
            if (args.size() < 3) throw QString("Usage: --crc-to-vatsys <ARTCC id or json> <template-profile> <output-profile> [VideoMaps] [--all-maps] [--no-navdata]");
            const QString maps = args.size() >= 4 ? args[3] : QDir(defaultCrcRoot()).filePath("VideoMaps");
            const auto result = crcToVatsys(args[0], maps, args[1], args[2], options);
            QTextStream(stdout) << result.profile << "\n" << result.summary.join("\n") << "\n";
            for (const auto &warning : result.warnings) QTextStream(stdout) << "Warning: " << warning << "\n";
            return 0;
        } catch (const QString &error) {
            QTextStream(stderr) << error << "\n";
            return 1;
        }
    }

    if (argc >= 4 && QString::fromLocal8Bit(argv[1]) == "--convert") {
        QCoreApplication cli(argc, argv);
        try {
            const QString file = QString::fromLocal8Bit(argv[2]);
            const QString destination = QString::fromLocal8Bit(argv[3]);
            const QString local = qEnvironmentVariable("LOCALAPPDATA");
            const QString maps = argc >= 5 ? QString::fromLocal8Bit(argv[4]) : local + "/CRC/VideoMaps";
            const QString base = argc >= 6 ? QString::fromLocal8Bit(argv[5]) : QString();
            const QString xplane = argc >= 7 ? QString::fromLocal8Bit(argv[6]) : QString();
            const auto p = inspect(file, maps);
            const auto result = convert(p, destination, base, xplane);
            QTextStream(stdout) << p.name << ": " << result.maps << " maps, " << result.segments << " segments\n";
            for (const auto &warning : result.warnings) QTextStream(stdout) << "Warning: " << warning << "\n";
            return 0;
        } catch (const QString &error) {
            QTextStream(stderr) << error << "\n";
            return 1;
        }
    }

    return runGui(argc, argv);
}
