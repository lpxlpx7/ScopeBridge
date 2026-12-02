// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "pages.h"
#include "pagewidgets.h"
#include "pathfield.h"
#include "vrc/converter.h"

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>

namespace scopebridge {

QWidget *createVrcPage(const QFont &logFont) {
    auto *vrcOuter = new QWidget;
    auto *vrcOuterLayout = new QVBoxLayout(vrcOuter); vrcOuterLayout->setContentsMargins(0, 0, 0, 0); vrcOuterLayout->setSpacing(12);
    auto *vrcPage = new QWidget;
    vrcOuterLayout->addWidget(scrollPage(vrcPage), 1);
    auto *vrcLayout = new QVBoxLayout(vrcPage); vrcLayout->setContentsMargins(0, 0, 12, 0); vrcLayout->setSpacing(12);
    QVBoxLayout *vrcCardLayout = nullptr;
    vrcLayout->addWidget(group(vrcCardLayout));
    vrcCardLayout->addWidget(sectionTitle("Files"));
    auto *vrcForm = makeForm(); vrcCardLayout->addLayout(vrcForm);
    auto *esSector = addPathField("esSector", "Sector (.sct):", QString(), false, vrcForm,
                           "EuroScope sector (*.sct *.sct2);;All files (*)", "EuroScope sector file");
    auto *esExtension = addPathField("esExtension", "Extension (.ese):", QString(), false, vrcForm,
                              "EuroScope extension (*.ese);;All files (*)", "Optional – found automatically");
    auto *vrcOutput = addPathField("vrcOutput", "Save to:", QDir::toNativeSeparators(QDir::homePath() + "/ScopeBridge-VRC"), true, vrcForm);
    vrcCardLayout->addWidget(secondary("Creates a VRC .sct2. Colors become #define names, fix and navaid names are resolved "
                                       "to coordinates, and non‑ASCII text is replaced. Source files are never changed."));
    QVBoxLayout *vrcOptionsLayout = nullptr;
    vrcLayout->addWidget(group(vrcOptionsLayout));
    vrcOptionsLayout->addWidget(sectionTitle("Include from .ese"));
    auto *vrcOptionRow = new QHBoxLayout; vrcOptionRow->setSpacing(16);
    auto *useFreetext = savedBox("vrcFreetext", "Free text as labels", true);
    auto *useSectorLines = savedBox("vrcSectorLines", "Sector lines as ARTCC LOW", true);
    auto *usePositions = savedBox("vrcPositions", "Positions as .pof", true);
    for (auto *box : {useFreetext, useSectorLines, usePositions}) vrcOptionRow->addWidget(box);
    vrcOptionRow->addStretch(); vrcOptionsLayout->addLayout(vrcOptionRow);
    QVBoxLayout *vrcLogLayout = nullptr;
    vrcLayout->addWidget(group(vrcLogLayout), 1);
    vrcLogLayout->addWidget(sectionTitle("Results"));
    auto *vrcLog = new QPlainTextEdit; vrcLog->setReadOnly(true); vrcLog->setFont(logFont);
    vrcLog->setMinimumHeight(140);
    vrcLog->setPlaceholderText("Choose a .sct file. A matching .ese next to it is picked up automatically.");
    vrcLogLayout->addWidget(vrcLog, 1);
    auto *vrcStatus = new QLabel("No sector selected."); vrcStatus->setObjectName("status"); vrcStatus->setWordWrap(true);
    auto *vrcGenerate = new QPushButton("Convert");
    vrcGenerate->setDefault(true);
    actionBar(vrcOuter, vrcStatus, vrcGenerate);

    auto updateVrcState = [=](bool pickExtension) {
        const QFileInfo info(esSector->text().trimmed());
        const QString sibling = info.dir().filePath(info.completeBaseName() + ".ese");
        if (pickExtension && info.isFile() && QFileInfo::exists(sibling)) esExtension->setText(QDir::toNativeSeparators(sibling));
        vrcGenerate->setEnabled(info.isFile());
        if (info.isFile()) setStatus(vrcStatus, "Ready to convert " + info.fileName() + ".");
        else if (esSector->text().trimmed().isEmpty()) setStatus(vrcStatus, "No sector selected.");
        else setStatus(vrcStatus, "The sector file can’t be found.", "warn");
    };
    QObject::connect(esSector, &QLineEdit::textChanged, vrcOuter, [=] { updateVrcState(true); });
    updateVrcState(false);
    QObject::connect(vrcGenerate, &QPushButton::clicked, vrcOuter, [=] {
        try {
            VrcOptions options;
            options.freetext = useFreetext->isChecked();
            options.sectorLines = useSectorLines->isChecked();
            options.positions = usePositions->isChecked();
            VrcResult result;
            { BusyCursor busy; setStatus(vrcStatus, "Converting…"); QApplication::processEvents();
              result = esToVrc(esSector->text().trimmed(), esExtension->text().trimmed(), vrcOutput->text().trimmed(), options); }
            QStringList lines{"Sector: " + QDir::toNativeSeparators(result.sector)};
            if (!result.pof.isEmpty()) lines << "Positions: " + QDir::toNativeSeparators(result.pof);
            lines << "" << result.summary;
            if (!result.warnings.isEmpty()) lines << "" << result.warnings;
            vrcLog->setPlainText(lines.join('\n'));
            const QString name = QFileInfo(result.sector).fileName();
            if (result.warnings.isEmpty()) setStatus(vrcStatus, "Created " + name + ".", "ok");
            else setStatus(vrcStatus, QString("Created %1 with %2 warning(s).").arg(name).arg(result.warnings.size()), "warn");
            QMessageBox::information(vrcOuter->window(), "Conversion Complete", "The VRC files were saved to:\n" + QDir::toNativeSeparators(QFileInfo(result.sector).absolutePath()));
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(result.sector).absolutePath()));
        } catch (const QString &e) {
            setStatus(vrcStatus, "Conversion failed.", "error");
            QMessageBox::critical(vrcOuter->window(), "Conversion Failed", e); vrcLog->setPlainText(e);
        }
    });
    return vrcOuter;
}

} // namespace scopebridge
