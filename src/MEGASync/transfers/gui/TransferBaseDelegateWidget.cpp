#include "TransferBaseDelegateWidget.h"

#include "MegaApplication.h"
#include "ThemeManager.h"

#include <QLayout>
#include <QPointer>

const QString TransferBaseDelegateWidget::GET_LINK_ICON = QStringLiteral("link-01");
const QString TransferBaseDelegateWidget::SHOW_IN_FOLDER_ICON = QStringLiteral("file-search-02");
const QString TransferBaseDelegateWidget::MISSING_FILE_ICON = QStringLiteral("file-question-02");
const QString TransferBaseDelegateWidget::ACTION_TOKEN = QStringLiteral("button-outline");
const QString TransferBaseDelegateWidget::ACTION_HOVER_TOKEN =
    QStringLiteral("button-outline-hover");

TransferBaseDelegateWidget::TransferBaseDelegateWidget(QWidget *parent)
    : QWidget(parent),
      mPreviousState(TransferData::TransferState::TRANSFER_NONE)
{
    connect(MegaSyncApp->getTransfersModel(), &TransfersModel::rowsAboutToBeRemoved, this, &TransferBaseDelegateWidget::onTransferRemoved);
}

void TransferBaseDelegateWidget::updateUi(const QExplicitlySharedDataPointer<TransferData> transferData, int)
{
    if(!mData || mData->mTag != transferData->mTag)
    {
        mPreviousState = TransferData::TransferState::TRANSFER_NONE;
    }

    bool sameTag(mData && mData->mTag == transferData->mTag ? true : false);

    mData = transferData;

    if(!sameTag)
    {
        mLastActionTransferIconName.clear();
        setType();
        setFileNameAndType();
    }
    updateTransferState();

    mPreviousState = mData->getState();
}

TransferBaseDelegateWidget::ActionHoverType TransferBaseDelegateWidget::setHover(bool isHover,
                                                                                 const QPoint& pos,
                                                                                 bool force)
{
    if (!mData)
    {
        return ActionHoverType::NONE;
    }

    // The position only matters while hovered (action under the mouse)
    const bool sameHover = mIsHoverApplied == isHover && (!isHover || mHoverPos == pos) &&
                           mHoverTag == mData->mTag && mHoverState == mData->getState();
    if (sameHover && !force)
    {
        return ActionHoverType::NONE;
    }

    mIsHoverApplied = isHover;
    mHoverPos = pos;
    mHoverTag = mData->mTag;
    mHoverState = mData->getState();

    return mouseHoverTransfer(isHover, pos);
}

void TransferBaseDelegateWidget::invalidateHover()
{
    mHoverTag = INVALID_HOVER_TAG;
}

bool TransferBaseDelegateWidget::stateHasChanged()
{
    return mPreviousState != mData->getState();
}

QExplicitlySharedDataPointer<TransferData> TransferBaseDelegateWidget::getData()
{
    return mData;
}

QModelIndex TransferBaseDelegateWidget::getCurrentIndex() const
{
    return mCurrentIndex;
}

void TransferBaseDelegateWidget::setCurrentIndex(const QModelIndex &currentIndex)
{
    mCurrentIndex = currentIndex;
}

void TransferBaseDelegateWidget::render(const QStyleOptionViewItem&, QPainter *painter, const QRegion &sourceRegion)
{
    QWidget::render(painter,QPoint(0,0),sourceRegion);
}

bool TransferBaseDelegateWidget::setActionTransferIcon(QAbstractButton* button,
                                                       const QString& iconName)
{
    bool update(false);

    auto oldIconName = mLastActionTransferIconName.value(button, QString());

    if (oldIconName.isEmpty() || oldIconName != iconName)
    {
        button->setIcon(Utilities::getCachedPixmap(iconName));
        mLastActionTransferIconName.insert(button, iconName);

        update = true;
    }

    return update;
}

bool TransferBaseDelegateWidget::setActionTransferIcon(QAbstractButton* button,
                                                       const QString& iconName,
                                                       const QString& colorToken)
{
    bool update(false);

    // The pixmap is painted at runtime, so the cache entry has to tell the tokens apart
    const QString cacheKey(iconName + QLatin1Char('|') + colorToken);
    auto oldIconName = mLastActionTransferIconName.value(button, QString());

    if (oldIconName.isEmpty() || oldIconName != cacheKey)
    {
        button->setIcon(QIcon(Utilities::getColoredPixmap(iconName,
                                                          Utilities::AttributeType::SMALL |
                                                              Utilities::AttributeType::THIN |
                                                              Utilities::AttributeType::OUTLINE,
                                                          colorToken,
                                                          button->iconSize())));
        mLastActionTransferIconName.insert(button, cacheKey);

        update = true;
    }

    return update;
}

bool TransferBaseDelegateWidget::isMouseHoverInAction(QAbstractButton* button,
                                                      const QPoint& mousePos)
{   
    if(button->testAttribute(Qt::WA_WState_Hidden))
    {
        return false;
    }

    auto actionGlobalPos = button->mapTo(this, QPoint(0,0));
    QRect actionGeometry(actionGlobalPos, button->size());

    return actionGeometry.contains(mousePos);
}

void TransferBaseDelegateWidget::onRetryTransfer()
{
    emit retryTransfer();
}

bool TransferBaseDelegateWidget::isDataStillValid()
{
    auto transferItem(qvariant_cast<TransferItem>(getCurrentIndex().data(Qt::DisplayRole)));
    return transferItem.getTransferData() && getData() &&
           transferItem.getTransferData() == getData();
}

QString TransferBaseDelegateWidget::getState(TRANSFER_STATES state)
{
    switch(state)
    {
        case TRANSFER_STATES::STATE_STARTING:
        {
            return tr("Starting…");
        }
        case TRANSFER_STATES::STATE_RETRYING:
        {
            return tr("Retrying");
        }
        case TRANSFER_STATES::STATE_UPLOADING:
        {
            return tr("Uploading…");
        }
        case TRANSFER_STATES::STATE_DOWNLOADING:
        {
            return tr("Downloading…");
        }
        case TRANSFER_STATES::STATE_SYNCING:
        {
            return tr("Syncing…");
        }
        case TRANSFER_STATES::STATE_COMPLETING:
        {
            return tr("Completing");
        }
        case TRANSFER_STATES::STATE_COMPLETED:
        {
            return tr("Completed");
        }
        case TRANSFER_STATES::STATE_PAUSED:
        {
            return tr("Paused");
        }
        case TRANSFER_STATES::STATE_FAILED:
        {
            return tr("Failed");
        }
        case TRANSFER_STATES::STATE_INQUEUE:
        {
            return tr("In queue");
        }
        case TRANSFER_STATES::STATE_INQUEUE_PARENTHESIS:
        {
            return tr("(in queue)");
        }
        case TRANSFER_STATES::STATE_RETRY:
        {
            return tr("Retry");
        }
        case TRANSFER_STATES::STATE_OUT_OF_STORAGE_SPACE:
        {
            return tr("Out of storage space");
        }
        case TRANSFER_STATES::STATE_OUT_OF_TRANSFER_QUOTA:
        {
            return tr("Out of transfer quota");
        }
        default:
        {
            return QString();
        }
    }
}

int TransferBaseDelegateWidget::getNameAvailableSize(QWidget *nameContainer, QWidget *syncLabel, QSpacerItem *spacer)
{
    return nameContainer->contentsRect().width() - syncLabel->contentsRect().width() - nameContainer->layout()->spacing()*2 - spacer->sizeHint().width();
}

QString TransferBaseDelegateWidget::getErrorText()
{
    return (getData() && getData()->mFailedTransfer && getData()->mFailedTransfer->isForeignOverquota())
                ? QCoreApplication::translate("MegaError", "Destination storage is full.")
                : getErrorInContext();
}

QString TransferBaseDelegateWidget::getErrorInContext()
{
    auto context (mega::MegaError::ErrorContexts::API_EC_DEFAULT);
    switch (getData()->mType)
    {
        case TransferData::TRANSFER_DOWNLOAD:
        case TransferData::TRANSFER_LTCPDOWNLOAD:
        {
            context = mega::MegaError::ErrorContexts::API_EC_DOWNLOAD;
            break;
        }
        case TransferData::TRANSFER_UPLOAD:
        {
            context = mega::MegaError::ErrorContexts::API_EC_UPLOAD;
            break;
        }
        default:
            break;
    }

    // SNC-4190/CON-556
    const char* errorStr = mega::MegaError::getErrorString(getData()->mErrorCode, context);
    const char* BUSINESS_ACCOUNT_EXPIRED_STR = "Business account has expired";

    if (strcmp(errorStr, BUSINESS_ACCOUNT_EXPIRED_STR) == 0)
    {
        // Change "Business account" to a more generic string, to also cover Pro-Flexi accounts
        return QCoreApplication::translate("MegaError", "Your account has expired");
    }

    return QCoreApplication::translate("MegaError", errorStr);
}

void TransferBaseDelegateWidget::onTransferRemoved(const QModelIndex &parent, int first, int last)
{
    if(getData())
    {
        for(int row = first; row <= last; ++row)
        {
            QModelIndex index = MegaSyncApp->getTransfersModel()->index(row, 0, parent);

            const auto d (qvariant_cast<TransferItem>(index.data()).getTransferData());

            if(d && (d->mTag >= getData()->mTag))
            {
                reset();
                //Found
                break;
            }
        }
    }
}

void TransferBaseDelegateWidget::reset()
{
    mPreviousState = TransferData::TransferState::TRANSFER_NONE;
    mData = nullptr;
    mLastActionTransferIconName.clear();
    invalidateHover();
}

bool TransferBaseDelegateWidget::event(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange || event->type() == ThemeManager::ThemeChanged)
    {
        //Reset to allow the delegate to repaint all items
        mPreviousState = TransferData::TransferState::TRANSFER_NONE;
    }

    if (event->type() == ThemeManager::ThemeChanged)
    {
        // Icon names do not change with the theme, so a cache hit would keep the old theme's
        // pixmaps on the buttons
        mLastActionTransferIconName.clear();
        invalidateHover();
    }

    return QWidget::event(event);
}
