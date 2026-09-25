#include "ScanningWidget.h"

#include "BlurredShadowEffect.h"
#include "TransferMetaData.h"
#include "ui_ScanningWidget.h"
#include "Utilities.h"

#include <QMovie>

namespace
{
constexpr qreal RATIO_1X(1.0);
constexpr qreal RATIO_2X(2.0);
const QLatin1String SCANNING_FILE(":/animations/scanning.gif");
const QLatin1String SCANNING_FILE_2X(":/animations/scanning@2x.gif");
const QLatin1String SCANNING_FILE_3X(":/animations/scanning@3x.gif");
}

ScanningWidget::ScanningWidget(QWidget *parent) :
    QWidget(parent),
    mUi(new Ui::ScanningWidget)
{
    mUi->setupUi(this);

    setRole(mUi->lStepTitle, "title");
    setRole(mUi->lStepDescription, "details");

    mUi->pBlockingStageCancel->setGraphicsEffect(CreateBlurredShadowEffect());
    connect(mUi->pBlockingStageCancel, &QPushButton::clicked,
            this, &ScanningWidget::onCancelClicked);

    mPreviousStage = mega::MegaTransfer::STATE_NONE;
}

ScanningWidget::~ScanningWidget()
{
    delete mUi;
}

void ScanningWidget::show()
{
    mUi->pBlockingStageCancel->show();
    mUi->pBlockingStageCancel->setEnabled(true);
    mUi->lStepTitle->setText(tr("Scanning"));
    mUi->lStepDescription->setText(QString());
}

void ScanningWidget::disableCancelButton()
{
    mUi->pBlockingStageCancel->setEnabled(false);
}

void ScanningWidget::onReceiveStatusUpdate(const FolderTransferUpdateEvent &event)
{
    const auto metaData = TransferMetaDataContainer::getAppDataByAppData(event.appData.c_str());
    if (metaData && (metaData->getPendingFiles() + metaData->getFileTransfersOK()) > 0)
    {
        const auto addedTransfers = metaData->getPendingFiles() + metaData->getFileTransfersOK();
        mUi->lStepTitle->setText(tr("Adding transfers…"));
        mUi->lStepDescription->setText(tr("%1/%2").arg(addedTransfers).arg(event.filecount));
    }
    else
    {
        switch (event.stage)
        {
            case mega::MegaTransfer::STAGE_SCAN:
            {
                mUi->lStepTitle->setText(tr("Scanning"));
                mUi->lStepDescription->setText(buildScanDescription(event.foldercount, event.filecount));
                break;
            }
            case mega::MegaTransfer::STAGE_CREATE_TREE:
            {
                mUi->lStepTitle->setText(tr("Creating folders"));
                mUi->lStepDescription->setText(tr("%1/%2").arg(event.createdfoldercount).arg(event.foldercount));
                break;
            }
        }
    }
    mPreviousStage = event.stage;
}

void ScanningWidget::onCancelClicked()
{
    emit cancel();
}

bool ScanningWidget::event(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange)
    {
        mUi->retranslateUi(this);
    }
    return QWidget::event(event);
}

QString ScanningWidget::buildScanDescription(const unsigned int& folderCount, const unsigned int& fileCount)
{
    QString folderStr = tr("%n folder", "", static_cast<int>(folderCount));
    QString fileStr = tr("%n file", "", static_cast<int>(fileCount));
    return tr("found %1, %2").arg(folderStr, fileStr);
}

void ScanningWidget::setRole(QObject *object, const char *name)
{
    object->setProperty("role", QString::fromLatin1(name));
}

QString ScanningWidget::formattedNode(const QString &name)
{
    const QString quote = QString::fromLatin1("");
    const QChar ellipsis(0x2026);
    return quote + name + quote + ellipsis;
}

QString ScanningWidget::getScanningFileName() const
{
    QString gifFile;
    qreal ratio(Utilities::getDevicePixelRatio());
    // Prefer downscaling a higher-resolution asset over upscaling a lower one
    // (fractional ratios such as 1.25 or 1.5 are common).
    if (ratio > RATIO_1X && ratio <= RATIO_2X)
    {
        gifFile = SCANNING_FILE_2X;
    }
    else if (ratio > RATIO_2X)
    {
        gifFile = SCANNING_FILE_3X;
    }
    else
    {
        gifFile = SCANNING_FILE;
    }
    return gifFile;
}
