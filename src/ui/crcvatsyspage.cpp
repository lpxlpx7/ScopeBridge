// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "pages.h"
#include "pagewidgets.h"
#include "pathfield.h"
#include "vatsys/fromcrc.h"

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QUrl>

namespace scopebridge {

QWidget *createCrcVatsysPage(const QFont &logFont) {
    auto *outer = new QWidget;
    auto *outerLayout = new QVBoxLayout(outer); outerLayout->setContentsMargins(0, 0, 0, 0); outerLayout->setSpacing(12);
    auto *page = new QWidget;
    outerLayout->addWidget(scrollPage(page), 1);
    auto *layout = new QVBoxLayout(page); layout->setContentsMargins(0, 0, 12, 0); layout->setSpacing(12);
    QVBoxLayout *card = nullptr;
    layout->addWidget(group(card));
    card->addWidget(sectionTitle("Files"));
    auto *form = makeForm(); card->addLayout(form);
    // A list rather than a combo box: Qlementine recurses without end when it polishes a combo box popup.
    auto *artcc = new QListWidget;
    artcc->addItems(crcArtccIds(defaultCrcRoot()));
    artcc->setFlow(QListView::LeftToRight);
    artcc->setWrapping(true);
    artcc->setSpacing(2);
    artcc->setFixedHeight(64);
    artcc->setToolTip("ARTCCs downloaded by CRC (" + QDir::toNativeSeparators(QDir(defaultCrcRoot()).filePath("ARTCCs")) + ")");
    form->addRow("ARTCC:", artcc);
    auto *maps = addPathField("crcVatsysMaps", "Video maps:", QDir::toNativeSeparators(QDir(defaultCrcRoot()).filePath("VideoMaps")),
                              true, form, {}, "CRC VideoMaps folder");
    auto *templateProfile = addPathField("crcVatsysTemplate", "Template profile:", QString(), true, form, {},
                                         "vatSys profile for colours, labels, strips and performance");
    auto *output = addPathField("crcVatsysOutput", "Save to:", QString(), true, form, {}, "New vatSys profile folder");
    card->addWidget(secondary("Builds a vatSys profile from a CRC ARTCC: one sector per CRC position, an ASD display for each "
                              "ERAM geo map, STARS area and tower, the GeoJSON video maps those displays use, and airports, "
                              "fixes and airways from CRC's NavData. CRC has no airspace volumes, so the profile has none. "
                              "Colours, labels, strips, performance, ATIS and CPDLC come from the template. Source files are never changed."));
    QVBoxLayout *optionsCard = nullptr;
    layout->addWidget(group(optionsCard));
    optionsCard->addWidget(sectionTitle("Options"));
    auto *row = new QHBoxLayout; row->setSpacing(16);
    auto *allMaps = savedBox("crcVatsysAllMaps", "Also convert maps no display uses", false);
    auto *navdata = savedBox("crcVatsysNavData", "Airports, fixes and airways from NavData", true);
    for (auto *box : {allMaps, navdata}) row->addWidget(box);
    row->addStretch(); optionsCard->addLayout(row);
    QVBoxLayout *logCard = nullptr;
    layout->addWidget(group(logCard), 1);
    logCard->addWidget(sectionTitle("Results"));
    auto *log = new QPlainTextEdit; log->setReadOnly(true); log->setFont(logFont); log->setMinimumHeight(140);
    log->setPlaceholderText("Choose an ARTCC and a template profile. The output folder is filled in automatically.");
    logCard->addWidget(log, 1);
    auto *status = new QLabel; status->setObjectName("status"); status->setWordWrap(true);
    auto *convert = new QPushButton("Convert");
    convert->setDefault(true);
    actionBar(outer, status, convert);

    QSettings settings;
    const auto saved = artcc->findItems(settings.value("crcVatsysArtcc").toString(), Qt::MatchExactly);
    if (!saved.isEmpty()) artcc->setCurrentItem(saved.first());
    else if (artcc->count() > 0) artcc->setCurrentRow(0);
    auto currentArtcc = [artcc] { return artcc->currentItem() ? artcc->currentItem()->text() : QString(); };

    auto update = [=](bool fill) {
        const QString id = currentArtcc();
        if (fill && !id.isEmpty()) {
            QSettings().setValue("crcVatsysArtcc", id);
            const QString base = templateProfile->text().trimmed().isEmpty() ? defaultVatsysProfiles()
                                                                              : QFileInfo(templateProfile->text().trimmed()).absolutePath();
            output->setText(QDir::toNativeSeparators(QDir(base).filePath(id + " ARTCC (ScopeBridge)")));
        }
        const bool ready = !id.isEmpty() && QFileInfo(templateProfile->text().trimmed()).isDir();
        convert->setEnabled(ready);
        if (id.isEmpty()) setStatus(status, "No CRC ARTCC data was found. Open the ARTCC in CRC once first.", "warn");
        else if (!ready) setStatus(status, "Choose a vatSys template profile.");
        else setStatus(status, "Ready to convert " + id + ".");
    };
    QObject::connect(artcc, &QListWidget::currentItemChanged, outer, [=] { update(true); });
    QObject::connect(templateProfile, &QLineEdit::textChanged, outer, [=] { update(output->text().trimmed().isEmpty()); });
    update(output->text().trimmed().isEmpty());

    QObject::connect(convert, &QPushButton::clicked, outer, [=] {
        try {
            CrcVatsysOptions options;
            options.allMaps = allMaps->isChecked();
            options.navdata = navdata->isChecked();
            VatsysResult result;
            { BusyCursor busy; setStatus(status, "Converting…"); QApplication::processEvents();
              result = crcToVatsys(currentArtcc(), maps->text().trimmed(), templateProfile->text().trimmed(),
                                   output->text().trimmed(), options); }
            QStringList lines{"Profile: " + QDir::toNativeSeparators(result.profile), ""};
            lines << result.summary;
            if (!result.warnings.isEmpty()) lines << "" << result.warnings;
            log->setPlainText(lines.join('\n'));
            const QString name = QFileInfo(result.profile).fileName();
            setStatus(status, QString("Created %1 with %2 warning(s).").arg(name).arg(result.warnings.size()), "warn");
            QMessageBox::information(outer->window(), "Conversion Complete",
                                     "The vatSys profile was saved to:\n" + QDir::toNativeSeparators(result.profile));
            QDesktopServices::openUrl(QUrl::fromLocalFile(result.profile));
        } catch (const QString &e) {
            setStatus(status, "Conversion failed.", "error");
            QMessageBox::critical(outer->window(), "Conversion Failed", e); log->setPlainText(e);
        }
    });
    return outer;
}

} // namespace scopebridge
