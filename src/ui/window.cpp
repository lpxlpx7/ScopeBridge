// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "window.h"
#include "pages.h"

#include <QApplication>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QDesktopServices>
#include <QEvent>
#include <QFontDatabase>
#include <QFrame>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QStackedWidget>
#include <QSvgRenderer>
#include <QTimer>
#include <QUrl>
#include <oclero/qlementine/style/QlementineStyle.hpp>

namespace scopebridge {

namespace {

QFont configureTheme(QApplication &app) {
    auto *style = new oclero::qlementine::QlementineStyle(&app);
    QApplication::setStyle(style);
    style->setThemeJsonPath(":/scopebridge/dark.json");
    // Typography: Segoe UI Variable (Windows 11 system font) is hinted for Windows screens and has
    // real semibold cuts, so small text stays crisp and evenly proportioned. Windows 10 falls back to Segoe UI.
    const QStringList families = QFontDatabase::families();
    const bool variable = families.contains("Segoe UI Variable Text");
    const QString uiFamily = variable ? QString("Segoe UI Variable Text") : QString("Segoe UI");
    const QString titleFamily = variable && families.contains("Segoe UI Variable Display") ? QString("Segoe UI Variable Display") : uiFamily;
    auto tune = [](QFont &font) { font.setStyleStrategy(QFont::PreferAntialias); };
    {
        auto theme = style->theme();
        for (QFont *font : {&theme.fontRegular, &theme.fontBold, &theme.fontCaption}) font->setFamily(uiFamily);
        for (QFont *font : {&theme.fontH1, &theme.fontH2, &theme.fontH3, &theme.fontH4, &theme.fontH5}) font->setFamily(titleFamily);
        theme.fontBold.setWeight(QFont::Normal);
        for (QFont *font : {&theme.fontRegular, &theme.fontBold, &theme.fontCaption, &theme.fontH1, &theme.fontH2,
                            &theme.fontH3, &theme.fontH4, &theme.fontH5, &theme.fontMonospace}) tune(*font);
        style->setTheme(theme);
    }
    QFont interfaceFont(uiFamily);
    interfaceFont.setPixelSize(13);
    tune(interfaceFont);
    app.setFont(interfaceFont);
    app.setStyleSheet(QString(R"(
        QLabel#title { font-family:"%1"; font-size:22px; font-weight:600; color:#ffffff; }
        QLabel#subtitle, QLabel#secondary, QLabel#status { color:#98989d; }
        QLabel#secondary { font-size:12px; }
        QLabel#section { font-size:13px; font-weight:600; color:#ffffff; }
        QLabel#status[state="ok"] { color:#30d158; }
        QLabel#status[state="warn"] { color:#ff9f0a; }
        QLabel#status[state="error"] { color:#ff453a; }
        QLabel#footer { color:#8e8e93; font-size:12px; }
        QFrame#group { background:#252527; border:1px solid #333336; border-radius:10px; }
        QFrame#segmented { background:#2c2c2e; border:1px solid #38383b; border-radius:7px; }
        QPushButton#segment { background:transparent; border:none; border-radius:5px; padding:3px 14px;
                              color:#d1d1d6; font-size:12px; min-height:18px; }
        QPushButton#segment:hover:!checked { background:#3a3a3c; }
        QPushButton#segment:checked { background:#636366; color:#ffffff; }
    )").arg(titleFamily));
    QFont logFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    for (const QString &candidate : {"SF Mono", "Cascadia Mono", "Consolas"})
        if (families.contains(candidate)) { logFont.setFamily(candidate); break; }
    logFont.setPixelSize(12);
    tune(logFont);
    return logFont;
}

void addFooter(QWidget &window, QVBoxLayout *root) {
    const QString repositoryUrl = "https://github.com/lpxlpx7/ScopeBridge";
    auto *footer = new QHBoxLayout; footer->setSpacing(6);
    auto *githubIcon = new QLabel;
    {
        const qreal ratio = window.devicePixelRatioF();
        QPixmap pixmap(QSize(16, 16) * ratio); pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        QSvgRenderer(QString(":/scopebridge/github.svg")).render(&painter);
        painter.end();
        pixmap.setDevicePixelRatio(ratio);
        githubIcon->setPixmap(pixmap);
    }
    githubIcon->setCursor(Qt::PointingHandCursor);
    githubIcon->setToolTip(repositoryUrl);
    struct ClickToOpen : QObject {
        QUrl url;
        ClickToOpen(const QUrl &u, QObject *parent) : QObject(parent), url(u) {}
        bool eventFilter(QObject *, QEvent *event) override {
            if (event->type() != QEvent::MouseButtonRelease) return false;
            QDesktopServices::openUrl(url); return true;
        }
    };
    githubIcon->installEventFilter(new ClickToOpen(QUrl(repositoryUrl), githubIcon));
    auto *githubLink = new QLabel(QString("Open source on <a style='color:#0a84ff; text-decoration:none' href=\"%1\">GitHub</a>").arg(repositoryUrl));
    githubLink->setObjectName("footer"); githubLink->setOpenExternalLinks(true); githubLink->setToolTip(repositoryUrl);
    auto *versionLabel = new QLabel("Version " SCOPEBRIDGE_VERSION); versionLabel->setObjectName("footer");
    footer->addWidget(githubIcon); footer->addWidget(githubLink); footer->addStretch(); footer->addWidget(versionLabel);
    root->addLayout(footer);
}

void checkForUpdates(QWidget &window) {
    auto *updates = new QNetworkAccessManager(&window);
    QTimer::singleShot(1800, &window, [updates, &window] {
        QNetworkRequest request(QUrl("https://api.github.com/repos/lpxlpx7/ScopeBridge/releases/latest"));
        request.setHeader(QNetworkRequest::UserAgentHeader, "ScopeBridge/" SCOPEBRIDGE_VERSION);
        auto *reply = updates->get(request);
        QObject::connect(reply, &QNetworkReply::finished, &window, [reply, &window] {
            const QByteArray payload = reply->readAll();
            const auto doc = QJsonDocument::fromJson(payload);
            const QString latest = doc.object().value("tag_name").toString().remove('v');
            const QString url = doc.object().value("html_url").toString();
            reply->deleteLater();
            if (latest.isEmpty() || url.isEmpty()) return;
            const auto currentParts = QString(SCOPEBRIDGE_VERSION).split('.');
            const auto latestParts = latest.split('.');
            bool newer = false;
            for (int i = 0; i < qMax(currentParts.size(), latestParts.size()); ++i) {
                const int current = i < currentParts.size() ? currentParts.at(i).toInt() : 0;
                const int available = i < latestParts.size() ? latestParts.at(i).toInt() : 0;
                if (available != current) { newer = available > current; break; }
            }
            if (newer && QMessageBox::question(&window, "Update available",
                    "ScopeBridge " + latest + " is available. Open the GitHub release page?") == QMessageBox::Yes)
                QDesktopServices::openUrl(QUrl(url));
        });
    });
}

} // namespace

int runGui(int argc, char **argv) {
    // DirectWrite gives smoother, better-spaced text than the legacy GDI engine.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "windows:fontengine=directwrite");
    QApplication app(argc, argv);
    app.setApplicationName("ScopeBridge");
    app.setOrganizationName("ScopeBridge");
    app.setApplicationVersion(SCOPEBRIDGE_VERSION);
    const QFont logFont = configureTheme(app);
    QSettings settings;

    QWidget window;
    window.setWindowTitle("ScopeBridge");
    window.setMinimumSize(900, 620);
    if (!window.restoreGeometry(settings.value("window/geometry").toByteArray())) window.resize(1180, 900);
    auto *root = new QVBoxLayout(&window); root->setContentsMargins(24, 18, 24, 12); root->setSpacing(14);

    // Header: title on the left, segmented control on the right.
    auto *heading = new QHBoxLayout; heading->setSpacing(16);
    auto *titleBlock = new QVBoxLayout; titleBlock->setSpacing(2);
    auto *title = new QLabel("ScopeBridge"); title->setObjectName("title"); titleBlock->addWidget(title);
    auto *subtitle = new QLabel; subtitle->setObjectName("subtitle"); titleBlock->addWidget(subtitle);
    heading->addLayout(titleBlock); heading->addStretch();
    auto *segmented = new QFrame; segmented->setObjectName("segmented");
    auto *segmentLayout = new QHBoxLayout(segmented); segmentLayout->setContentsMargins(2, 2, 2, 2); segmentLayout->setSpacing(2);
    auto *modeGroup = new QButtonGroup(&window); modeGroup->setExclusive(true);
    {
        int id = 0;
        for (const QString &text : {QString("CRC → EuroScope"), QString("EuroScope → VRC"), QString("EuroScope → vatSys"), QString("CRC → vatSys")}) {
            auto *button = new QPushButton(text); button->setObjectName("segment");
            button->setCheckable(true); button->setCursor(Qt::PointingHandCursor); button->setFocusPolicy(Qt::NoFocus);
            modeGroup->addButton(button, id++); segmentLayout->addWidget(button);
        }
    }
    heading->addWidget(segmented, 0, Qt::AlignVCenter);
    root->addLayout(heading);
    auto *pages = new QStackedWidget; root->addWidget(pages, 1);
    auto *crc = new CrcPage(logFont);
    pages->addWidget(crc);
    pages->addWidget(createVrcPage(logFont));
    pages->addWidget(createVatsysPage(logFont));
    pages->addWidget(createCrcVatsysPage(logFont));
    addFooter(window, root);

    auto setMode = [=](int index) {
        if (auto *button = modeGroup->button(index)) button->setChecked(true);
        pages->setCurrentIndex(index);
        subtitle->setText(index == 0 ? "Build a EuroScope package from a saved CRC display."
                          : index == 1 ? "Convert a EuroScope sector into a VRC sector file."
                          : index == 2 ? "Convert a EuroScope FIR into a vatSys profile."
                                       : "Convert a CRC ARTCC into a vatSys profile.");
    };
    QObject::connect(modeGroup, &QButtonGroup::idClicked, &window, setMode);
    setMode(qBound(0, settings.value("window/tab", 0).toInt(), 3));
    auto *findShortcut = new QShortcut(QKeySequence::Find, &window);
    QObject::connect(findShortcut, &QShortcut::activated, &window, [setMode, crc] {
        setMode(0);
        crc->focusSearch();
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &window, [&] {
        settings.setValue("window/geometry", window.saveGeometry());
        settings.setValue("window/tab", modeGroup->checkedId());
    });
    checkForUpdates(window);
    window.show();
    return app.exec();
}

} // namespace scopebridge
