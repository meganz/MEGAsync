#include "ChangeLogDialog.h"

#include "Preferences.h"
#include "ServiceUrls.h"
#include "ThemeManager.h"
#include "TokenParserWidgetManager.h"
#include "ui_ChangeLogDialog.h"

#include <QDesktopServices>
#include <QString>
#include <QtConcurrent/QtConcurrent>
#include <QtCore>
#include <QUrl>

QString getArchitectureString()
{
    QString architecture;
    const QString separationString{QStringLiteral(" ") + QChar(0x2022) + QStringLiteral(" ")};

    constexpr bool is32bits{sizeof(char*) == 4};
    if(is32bits)
    {
        architecture.append(separationString + QStringLiteral("32-bit"));
    }

    constexpr bool is64bits{sizeof(char*) == 8};
    if(is64bits)
    {
        architecture.append(separationString + QStringLiteral("64-bit"));
    }
    return architecture;
}

ChangeLogDialog::ChangeLogDialog(QString version, QString SDKversion, QString changeLog, QWidget *parent) :
    QDialog(parent),
    ui(new Ui::ChangeLogDialog)
{
    ui->setupUi(this);

#ifdef Q_OS_MACOS
    setWindowFlags(windowFlags() | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    ui->bMEGAlogo->setIcon(QIcon(QLatin1String(":/images/mega_rec_icon.svg")));
#endif

#ifdef Q_OS_LINUX
    setWindowFlags(windowFlags() | Qt::WindowCloseButtonHint);
#endif

    tweakStrings();

    ui->lCopyright->setText(ui->lCopyright->text().arg(QDate::currentDate().year()));
    ui->tChangelog->document()->setDocumentMargin(16.0);
    ui->labelArchitecture->setText(getArchitectureString());
    ui->lVersion->setText(version);
    ui->lSDKVersion->setText(QString::fromLatin1(" (") + SDKversion + QString::fromLatin1(")"));
    setChangeLogNotes(changeLog);
}

ChangeLogDialog::~ChangeLogDialog()
{
    delete ui;
}

void ChangeLogDialog::setChangeLogNotes(QString notes)
{
    QColor colorPrimary =
        TokenParserWidgetManager::instance()->getColor(QLatin1String("text-primary"));
    QColor colorSecondary =
        TokenParserWidgetManager::instance()->getColor(QLatin1String("text-secondary"));
    QString changelog = QCoreApplication::translate("Preferences", notes.toUtf8().constData());
    ui->tChangelog->setHtml(
        QString::fromUtf8("<p style='line-height: 119%; font-weight: 600;'><span style='margin: "
                          "16px; font-family: Inter; font-size:12px; color: %1'>")
            .arg(colorPrimary.name()) +
        tr("New in this version:") + QString::fromUtf8("</span></p>") +
        QString::fromUtf8("<p style=' line-height: 146%; font-weight: 400;'><span "
                          "style='font-family: Inter; font-size:12px; color: %1'>")
            .arg(colorSecondary.name()) +
        changelog.replace(QString::fromUtf8("\n"), QString::fromUtf8("<br>")) +
        QString::fromUtf8("</span></p>"));
}

void ChangeLogDialog::on_bTerms_clicked()
{
    Utilities::openUrl(ServiceUrls::getServiceTermsUrl());
}

void ChangeLogDialog::on_bPolicy_clicked()
{
    Utilities::openUrl(ServiceUrls::getServicePolicyUrl());
}

void ChangeLogDialog::on_bAck_clicked()
{
    Utilities::openUrl(ServiceUrls::getAcknowledgementsUrl());
}

bool ChangeLogDialog::event(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange || event->type() == ThemeManager::ThemeChanged)
    {
        if (event->type() == QEvent::LanguageChange)
        {
            ui->retranslateUi(this);
            tweakStrings();
        }
        setChangeLogNotes(Preferences::CHANGELOG);
    }

    return QDialog::event(event);
}

void ChangeLogDialog::tweakStrings()
{
    ui->lLGPL->setText(ui->lLGPL->text().replace(QString::fromUtf8("[A]"),
                                              QString::fromUtf8("<html><p style='line-height: 16px;'>"))
                                        .replace(QString::fromUtf8("[C]"),
                                              QString::fromUtf8("&copy;"))
                                        .replace(QString::fromUtf8("[/A]"),
                                                QString::fromUtf8("</p></html>")));
}
