// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "pages.h"
#include "pagewidgets.h"
#include "pathfield.h"
#include "vatsys/converter.h"

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>

namespace scopebridge {

QWidget *createVatsysPage(const QFont &logFont) {
    auto *outer = new QWidget;
    auto *outerLayout = new QVBoxLayout(outer); outerLayout->setContentsMargins(0, 0, 0, 0); outerLayout->setSpacing(12);
    auto *page = new QWidget;
    outerLayout->addWidget(scrollPage(page), 1);
    auto *layout = new QVBoxLayout(page); layout->setContentsMargins(0, 0, 12, 0); layout->setSpacing(12);
    QVBoxLayout *card = nullptr;
    layout->addWidget(group(card));
    card->addWidget(sectionTitle("Files"));
    auto *form = makeForm(); card->addLayout(form);
    auto *sector = addPathField("vatsysSector", "Sector (.sct):", QString(), false, form,
                                "EuroScope sector (*.sct *.sct2);;All files (*)", "EuroScope FIR sector, e.g. ZSHA\\ZSHA.sct");
    auto *extension = addPathField("vatsysExtension", "Extension (.ese):", QString(), false, form,
                                   "EuroScope extension (*.ese);;All files (*)", "Required – found automatically");
    auto *templateProfile = addPathField("vatsysTemplate", "Template profile:", QString(), true, form, {},
                                         "vatSys profile folder – found automatically by FIR code");
    auto *output = addPathField("vatsysOutput", "Save to:", QString(), true, form, {}, "New vatSys profile folder");
    card->addWidget(secondary("Builds a vatSys profile for this FIR only: airspace (fixes, navaids, airports, airways, SIDs/STARs), "
                              "sectors, volumes, display positions and maps come from the .sct/.ese. Colours, labels, strips, "
                              "performance, ATIS and CPDLC are copied from the template. Source files are never changed."));
    QVBoxLayout *optionsCard = nullptr;
    layout->addWidget(group(optionsCard));
    optionsCard->addWidget(sectionTitle("Options"));
    auto *row = new QHBoxLayout; row->setSpacing(16);
    auto *plugins = savedBox("vatsysPlugins", "Copy template plugins unchanged", true);
    auto *freetext = savedBox("vatsysFreetext", "Free text as label maps", true);
    auto *procedures = savedBox("vatsysProcedures", "SID/STAR diagrams as maps", true);
    for (auto *box : {plugins, freetext, procedures}) row->addWidget(box);
    row->addStretch(); optionsCard->addLayout(row);
    QVBoxLayout *logCard = nullptr;
    layout->addWidget(group(logCard), 1);
    logCard->addWidget(sectionTitle("Results"));
    auto *log = new QPlainTextEdit; log->setReadOnly(true); log->setFont(logFont); log->setMinimumHeight(140);
    log->setPlaceholderText("Choose a FIR .sct file. The matching .ese, a template profile and the output folder are filled in automatically.");
    logCard->addWidget(log, 1);
    auto *status = new QLabel("No sector selected."); status->setObjectName("status"); status->setWordWrap(true);
    auto *convert = new QPushButton("Convert");
    convert->setDefault(true);
    actionBar(outer, status, convert);

    auto update = [=](bool fill) {
        const QFileInfo info(sector->text().trimmed());
        const QString fir = info.completeBaseName().toUpper();
        if (fill && info.isFile()) {
            const QString sibling = info.dir().filePath(info.completeBaseName() + ".ese");
            if (QFileInfo::exists(sibling)) extension->setText(QDir::toNativeSeparators(sibling));
            const QString profiles = defaultVatsysProfiles();
            const QString found = findVatsysTemplate(profiles, fir);
            if (!found.isEmpty()) templateProfile->setText(QDir::toNativeSeparators(found));
            const QString base = templateProfile->text().trimmed().isEmpty() ? profiles : QFileInfo(templateProfile->text().trimmed()).absolutePath();
            output->setText(QDir::toNativeSeparators(QDir(base).filePath(fir + " FIR (ScopeBridge)")));
        }
        convert->setEnabled(info.isFile());
        if (info.isFile()) setStatus(status, "Ready to convert " + info.fileName() + ".");
        else if (sector->text().trimmed().isEmpty()) setStatus(status, "No sector selected.");
        else setStatus(status, "The sector file can’t be found.", "warn");
    };
    QObject::connect(sector, &QLineEdit::textChanged, outer, [=] { update(true); });
    update(false);
    QObject::connect(convert, &QPushButton::clicked, outer, [=] {
        try {
            VatsysOptions options;
            options.copyPlugins = plugins->isChecked();
            options.freetext = freetext->isChecked();
            options.procedures = procedures->isChecked();
            VatsysResult result;
            { BusyCursor busy; setStatus(status, "Converting…"); QApplication::processEvents();
              result = esToVatsys(sector->text().trimmed(), extension->text().trimmed(), templateProfile->text().trimmed(),
                                  output->text().trimmed(), options); }
            QStringList lines{"Profile: " + QDir::toNativeSeparators(result.profile), ""};
            lines << result.summary;
            if (!result.warnings.isEmpty()) lines << "" << result.warnings;
            log->setPlainText(lines.join('\n'));
            const QString name = QFileInfo(result.profile).fileName();
            if (result.warnings.isEmpty()) setStatus(status, "Created " + name + ".", "ok");
            else setStatus(status, QString("Created %1 with %2 warning(s).").arg(name).arg(result.warnings.size()), "warn");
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
