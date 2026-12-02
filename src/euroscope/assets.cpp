// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "assets.h"
#include "common/files.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace scopebridge {

namespace {

QString projectRoot() {
    const QString local = qEnvironmentVariable("SCOPEBRIDGE_ASSETS");
    if (!local.isEmpty()) return local;
    return QCoreApplication::applicationDirPath() + "/assets";
}

void copyRequired(const QString &from, const QString &to) {
    if (!QFileInfo(from).isFile()) throw QString("Required package asset is missing: %1").arg(from);
    if (QFileInfo::exists(to) && !QFile::remove(to)) throw QString("Cannot replace %1").arg(to);
    if (!QFile::copy(from, to)) throw QString("Cannot copy %1 to %2").arg(from, to);
}

void copyTree(const QString &from, const QString &to) {
    if (!QDir(from).exists() || !QDir().mkpath(to)) throw QString("Cannot copy assets from %1 to %2").arg(from, to);
    const QDir source(from);
    for (const QFileInfo &item : source.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString dest = QDir(to).filePath(item.fileName());
        if (item.isDir()) copyTree(item.filePath(), dest);
        else copyRequired(item.filePath(), dest);
    }
}

QString rendererDll() {
    const QString asset = QDir(projectRoot()).filePath("JurinasRenderer.dll");
    if (QFileInfo::exists(asset)) return asset;
    throw QString("Renderer DLL is missing from ScopeBridge/assets. Rebuild and package the x86 plugin first.");
}

} // namespace

void installAssets(const QString &folder) {
    const QString assets = projectRoot();
    const QString plugins = QDir(folder).filePath("Plugins");
    if (!QDir().mkpath(QDir(plugins).filePath("JurinasRenderer"))) throw QString("Cannot create Plugins/JurinasRenderer");
    copyRequired(rendererDll(), QDir(plugins).filePath("JurinasRenderer/JurinasRenderer.dll"));
    copyTree(QDir(assets).filePath("TopSky"), QDir(plugins).filePath("TopSky"));
    // This ZME reference shipped with a Japan airspace file; do not apply
    // RJxx altitude rules to a different ARTCC. Keep the rest of its theme.
    write(QDir(plugins).filePath("TopSky/TopSkyAirspace.txt"), "; ScopeBridge: no ARTCC-specific TopSky airspace definitions supplied.\n");
    const QString sym = QDir(assets).filePath("Symbology.txt");
    if (QFileInfo::exists(sym)) {
        QDir().mkpath(QDir(folder).filePath("Settings"));
        copyRequired(sym, QDir(folder).filePath("Settings/Symbology.txt"));
    } else throw QString("EuroScope symbology preset is missing: %1").arg(sym);
    const QString general =
        "; ScopeBridge default radar settings\n"
        "; Transition altitude / level: 18000 ft / FL180\n"
        "m_TransitionAltitude:18000\n"
        "m_TransitionLevel:180\n"
        "; Default one-minute line display\n"
        "m_OneMinuteLine:1\n"
        "m_OneMinuteLineLength:1\n";
    write(QDir(folder).filePath("Settings/General.txt"), general);
}

} // namespace scopebridge
