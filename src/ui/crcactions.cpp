// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "pages.h"
#include "pagewidgets.h"
#include "common/files.h"
#include "crc/profile.h"
#include "euroscope/package.h"

#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QUrl>

namespace scopebridge {

Profile CrcPage::preview() {
    auto *selected = profileList->currentItem();
    if (!selected) throw QString("Select a profile from the list first.");
    table->setSortingEnabled(false);
    table->setRowCount(0);
    Profile p;
    { BusyCursor busy; p = inspect(selected->data(Qt::UserRole).toString(), maps->text().trimmed()); }
    int active = 0;
    for (const auto &map : p.maps) if (map.selected) ++active;
    setStatus(status, QString("%1 · %2").arg(p.artcc, p.facility), p.warnings.isEmpty() ? "" : "warn");
    mapSummary->setText(QString("%1 of %2 maps visible by default.").arg(active).arg(p.maps.size()));
    log->setPlainText(p.warnings.isEmpty() ? "Profile loaded." : p.warnings.join("\n"));
    for (const auto &map : p.maps) {
        const int r = table->rowCount(); table->insertRow(r);
        auto *state = new QTableWidgetItem(map.selected ? "●  On" : "○  Off");
        state->setForeground(map.selected ? QColor("#30d158") : QColor("#8e8e93"));
        table->setItem(r, 0, state);
        auto *name = new QTableWidgetItem(map.name); name->setToolTip(map.source);
        if (!map.selected) name->setForeground(QColor("#aeaeb2"));
        table->setItem(r, 1, name);
        auto *id = new QTableWidgetItem(map.id); id->setForeground(QColor("#8e8e93")); id->setToolTip(map.id);
        table->setItem(r, 2, id);
    }
    table->setSortingEnabled(true);
    return p;
}

void CrcPage::resetProfiles(const QString &message) {
    profileList->clear(); table->setSortingEnabled(false); table->setRowCount(0);
    profileCount->setText(QString());
    mapSummary->setText("Select a profile to see its video maps.");
    generate->setEnabled(false); refresh->setEnabled(false);
    setStatus(status, message);
}

void CrcPage::loadSectors() {
    sectorList->clear(); clearSector->setEnabled(false);
    const QDir sectorDir(sectorDirectory->text().trimmed());
    if (sectorDirectory->text().trimmed().isEmpty() || !sectorDir.exists()) return;
    for (const auto &file : sectorDir.entryInfoList({"*.sct"}, QDir::Files | QDir::Readable, QDir::Name)) {
        auto *item = new QListWidgetItem(file.fileName());
        item->setData(Qt::UserRole, file.absoluteFilePath());
        item->setToolTip(QDir::toNativeSeparators(file.absoluteFilePath()));
        sectorList->addItem(item);
    }
}

void CrcPage::filterProfiles(const QString &query) {
    int visible = 0;
    for (int i = 0; i < profileList->count(); ++i) {
        auto *item = profileList->item(i);
        const bool match = item->text().contains(query, Qt::CaseInsensitive) || item->toolTip().contains(query, Qt::CaseInsensitive);
        item->setHidden(!match);
        if (match) ++visible;
    }
    if (profileList->count() > 0)
        profileCount->setText(query.isEmpty() ? QString("%1 profiles").arg(profileList->count())
                                              : QString("%1 of %2 profiles").arg(visible).arg(profileList->count()));
}

void CrcPage::connectActions() {
    QObject::connect(scan, &QPushButton::clicked, this, [this] {
        QSignalBlocker blocked(profileList);
        resetProfiles("Scanning…");
        QStringList errors;
        QList<ProfileEntry> entries;
        try { BusyCursor busy; entries = scanProfiles(profiles->text().trimmed(), errors); }
        catch (const QString &e) {
            profileCount->setText(QString());
            log->setPlainText(e);
            setStatus(status, "No profiles found.", "error");
            return;
        }
        for (const auto &entry : entries) {
            auto *item = new QListWidgetItem(entry.name);
            item->setData(Qt::UserRole, entry.path);
            item->setToolTip(entry.artcc.isEmpty() ? entry.name : entry.artcc + "  /  " + entry.name);
            profileList->addItem(item);
        }
        loadSectors();
        filterProfiles(profileSearch->text());
        if (entries.isEmpty()) profileCount->setText(QString());
        log->setPlainText(errors.isEmpty() ? QString()
                                            : QString("Skipped %1 invalid file(s):\n").arg(errors.size()) + errors.join("\n"));
        if (entries.isEmpty()) setStatus(status, "No named profiles found.", "warn");
        else setStatus(status, "Select a profile.");
    });
    QObject::connect(profileSearch, &QLineEdit::textChanged, this, &CrcPage::filterProfiles);
    QObject::connect(profiles, &QLineEdit::textChanged, this, [this] {
        sectorList->clear(); clearSector->setEnabled(false);
        resetProfiles("Scan the selected folder.");
    });
    QObject::connect(sectorDirectory, &QLineEdit::textChanged, this, &CrcPage::loadSectors);
    QObject::connect(sectorList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *current) {
        clearSector->setEnabled(current != nullptr);
    });
    QObject::connect(clearSector, &QPushButton::clicked, this, [this] {
        sectorList->clearSelection(); sectorList->setCurrentItem(nullptr);
    });
    QObject::connect(profileList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *current) {
        generate->setEnabled(current != nullptr);
        refresh->setEnabled(current != nullptr);
        if (!current) { table->setRowCount(0); return; }
        try { preview(); }
        catch (const QString &e) { table->setRowCount(0); setStatus(status, "Couldn’t load this profile.", "error"); log->setPlainText(e); }
    });
    QObject::connect(refresh, &QPushButton::clicked, this, [this] {
        try { preview(); }
        catch (const QString &e) { setStatus(status, "Couldn’t load the video maps.", "error"); log->setPlainText(e); }
    });
    QObject::connect(generate, &QPushButton::clicked, this, [this] {
        try {
            const auto p = preview();
            const QString baseSector = sectorList->currentItem()
                ? sectorList->currentItem()->data(Qt::UserRole).toString() : QString();
            auto use = [](QCheckBox *box) { return box->isEnabled() && box->isChecked(); };
            XPlaneOptions navOptionsValue{use(importFixes), use(importNavaids), use(importAirways), use(importProcedures)};
            const auto view = p.view;
            auto center = view.value("Center").toObject();
            if (center.isEmpty()) center = view.value("CurrentPrefSet").toObject().value("DisplayCenter").toObject();
            navOptionsValue.areaOnly = areaOnly->isChecked();
            navOptionsValue.centerLat = center.value("Lat").toDouble(35);
            navOptionsValue.centerLon = center.value("Lon").toDouble(-90);
            navOptionsValue.rangeNm = view.value("Range").toDouble(view.value("CurrentPrefSet").toObject().value("Range").toDouble(100));
            const QString destination = output->text().trimmed();
            Result result;
            { BusyCursor busy; setStatus(status, "Generating…"); QApplication::processEvents();
              result = convert(p, destination, baseSector, xplane->text().trimmed(), navOptionsValue); }
            const QString path = QDir::toNativeSeparators(QDir(destination).filePath(safe(p.artcc + "_" + p.name)));
            const QString summary = QString("%1 maps, %2 segments").arg(result.maps).arg(result.segments);
            if (result.warnings.isEmpty()) setStatus(status, "Done. " + summary + ".", "ok");
            else setStatus(status, QString("Done with %1 warning(s). %2.").arg(result.warnings.size()).arg(summary), "warn");
            log->setPlainText("Package: " + path + (result.warnings.isEmpty() ? "" : "\n" + result.warnings.join("\n")));
            QMessageBox::information(window(), "Package Created", "The EuroScope files were saved to:\n" + path);
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        } catch (const QString &e) {
            setStatus(status, "Generation failed.", "error");
            QMessageBox::critical(window(), "Generation Failed", e); log->setPlainText(e);
        }
    });
    QObject::connect(profileList, &QListWidget::itemDoubleClicked, this, [this] { if (generate->isEnabled()) generate->click(); });
}

} // namespace scopebridge
