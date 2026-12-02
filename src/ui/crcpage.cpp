// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "pages.h"
#include "pagewidgets.h"
#include "pathfield.h"

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>

namespace scopebridge {

CrcPage::CrcPage(const QFont &logFont) {
    auto *outerLayout = new QVBoxLayout(this); outerLayout->setContentsMargins(0, 0, 0, 0); outerLayout->setSpacing(12);
    auto *crcPage = new QWidget;
    outerLayout->addWidget(scrollPage(crcPage), 1);
    auto *layout = new QVBoxLayout(crcPage); layout->setContentsMargins(0, 0, 12, 0); layout->setSpacing(12);
    const QString local = qEnvironmentVariable("LOCALAPPDATA");

    QVBoxLayout *sourceLayout = nullptr;
    layout->addWidget(group(sourceLayout));
    sourceLayout->addWidget(sectionTitle("Sources"));
    auto *form = makeForm(); sourceLayout->addLayout(form);
    profiles = addPathField("profiles", "CRC profiles:", QDir::toNativeSeparators(local + "/CRC/Profiles"), true, form);
    maps = addPathField("videoMaps", "Video maps:", QDir::toNativeSeparators(local + "/CRC/VideoMaps"), true, form);
    sectorDirectory = addPathField("sectors", "Sector files:", QDir::toNativeSeparators(QDir::homePath()), true, form);
    output = addPathField("output", "Save to:", QDir::toNativeSeparators(QDir::homePath() + "/ScopeBridge-Output"), true, form);
    maps->setToolTip("The VideoMaps root, or a single ARTCC folder.");
    const QString defaultXplane = "D:/SteamLibrary/steamapps/common/X-Plane 12/Custom Data";
    xplane = addPathField("xplane", "X-Plane data:", QDir(defaultXplane).exists() ? QDir::toNativeSeparators(defaultXplane) : QString(),
                         true, form, QString(), "Optional – X-Plane Custom Data folder");
    auto *navRow = new QWidget;
    auto *navOptions = new QHBoxLayout(navRow); navOptions->setContentsMargins(0, 0, 0, 0); navOptions->setSpacing(16);
    importFixes = savedBox("fixes", "Fixes", false);
    importNavaids = savedBox("navaids", "VOR / NDB", false);
    importAirways = savedBox("airways", "Airways", false);
    importProcedures = savedBox("cifp", "CIFP summary", false);
    areaOnly = savedBox("areaOnly", "Profile area only", true);
    areaOnly->setToolTip("Keep fixes and navaids near the selected CRC display.");
    for (auto *box : {importFixes, importNavaids, importAirways, importProcedures, areaOnly}) navOptions->addWidget(box);
    navOptions->addStretch();
    form->addRow("Import:", navRow);
    auto *navHint = new QLabel; navHint->setObjectName("secondary"); navHint->setWordWrap(true);
    form->addRow(QString(), navHint);
    const QList<QCheckBox *> navCategories{importFixes, importNavaids, importAirways, importProcedures};
    auto updateNavState = [=] {
        const QString path = xplane->text().trimmed();
        const bool valid = !path.isEmpty() && QFileInfo(path).isDir();
        bool any = false;
        for (auto *box : navCategories) { box->setEnabled(valid); any = any || box->isChecked(); }
        areaOnly->setEnabled(valid && any);
        navHint->setText(path.isEmpty() ? QString()
                         : !valid ? "The X-Plane folder can’t be found."
                         : any ? "The X-Plane folder is only read, never modified."
                               : QString());
        form->setRowVisible(navHint, !navHint->text().isEmpty());
    };
    QObject::connect(xplane, &QLineEdit::textChanged, this, updateNavState);
    for (auto *box : navCategories) QObject::connect(box, &QCheckBox::toggled, this, updateNavState);
    updateNavState();

    auto *panels = new QSplitter(Qt::Horizontal);
    panels->setChildrenCollapsible(false);
    panels->setHandleWidth(12);
    panels->setMinimumHeight(320);
    QVBoxLayout *profileLayout = nullptr;
    auto *profilePanel = group(profileLayout);
    auto *profileBar = new QHBoxLayout;
    profileCount = secondary(QString()); profileCount->setWordWrap(false);
    profileBar->addWidget(sectionTitle("Profiles")); profileBar->addWidget(profileCount); profileBar->addStretch();
    scan = new QPushButton("Scan"); profileBar->addWidget(scan);
    profileLayout->addLayout(profileBar);
    profileSearch = new QLineEdit;
    profileSearch->setPlaceholderText("Search");
    profileSearch->setClearButtonEnabled(true);
    profileLayout->addWidget(profileSearch);
    profileList = new QListWidget;
    profileList->setSelectionMode(QAbstractItemView::SingleSelection);
    profileList->setToolTip("Double-click to generate.");
    profileList->setMinimumHeight(90);
    profileLayout->addWidget(profileList, 1);
    auto *sectorBar = new QHBoxLayout;
    auto *sectorOptional = secondary("Optional"); sectorOptional->setWordWrap(false);
    sectorOptional->setToolTip("Keeps navigation, airports and runways from an existing EuroScope sector.");
    sectorBar->addWidget(sectionTitle("Base Sector")); sectorBar->addWidget(sectorOptional); sectorBar->addStretch();
    clearSector = new QPushButton("Clear"); clearSector->setEnabled(false); sectorBar->addWidget(clearSector);
    profileLayout->addSpacing(4);
    profileLayout->addLayout(sectorBar);
    sectorList = new QListWidget;
    sectorList->setSelectionMode(QAbstractItemView::SingleSelection);
    sectorList->setMinimumHeight(72);
    sectorList->setMaximumHeight(120);
    profileLayout->addWidget(sectorList);
    panels->addWidget(profilePanel);

    QVBoxLayout *mapLayout = nullptr;
    auto *mapPanel = group(mapLayout);
    auto *mapBar = new QHBoxLayout;
    mapBar->addWidget(sectionTitle("Video Maps")); mapBar->addStretch();
    refresh = new QPushButton("Refresh"); refresh->setEnabled(false); mapBar->addWidget(refresh);
    mapLayout->addLayout(mapBar);
    mapSummary = secondary("Select a profile to see its video maps.");
    mapLayout->addWidget(mapSummary);
    table = new QTableWidget(0, 3); table->setHorizontalHeaderLabels({"Visible", "Name", "CRC ID"});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    table->setColumnWidth(2, 130);
    table->setTextElideMode(Qt::ElideMiddle);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table->horizontalHeader()->setHighlightSections(false);
    table->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);  // keep the profile's own order until the user sorts
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(24);
    table->setShowGrid(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setWordWrap(false);
    mapLayout->addWidget(table, 1);
    log = new QPlainTextEdit; log->setReadOnly(true); log->setFont(logFont);
    log->setMinimumHeight(56); log->setMaximumHeight(88);
    log->setPlaceholderText("Messages appear here.");
    mapLayout->addWidget(log);
    panels->addWidget(mapPanel);
    panels->setStretchFactor(0, 1);
    panels->setStretchFactor(1, 2);
    if (!panels->restoreState(QSettings().value("window/splitter").toByteArray())) panels->setSizes({400, 740});
    layout->addWidget(panels, 1);

    status = new QLabel("Scan your CRC profiles to begin."); status->setObjectName("status"); status->setWordWrap(true);
    generate = new QPushButton("Generate Package");
    generate->setEnabled(false);
    generate->setDefault(true);
    actionBar(this, status, generate);
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, panels, [panels] {
        QSettings().setValue("window/splitter", panels->saveState());
    });

    connectActions();
    loadSectors();
}

void CrcPage::focusSearch() {
    profileSearch->setFocus();
    profileSearch->selectAll();
}

} // namespace scopebridge
