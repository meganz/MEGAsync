#include "TransferManagerDelegateWidget.h"

#include "InfoDialogTransferDelegateWidget.h"
#include "megaapi.h"
#include "MegaApplication.h"
#include "MegaTransferView.h"
#include "ThemeManager.h"
#include "tokenizer/TokenizableItems/TokenizableButtons.h"
#include "TransferWidgetColumnsManager.h"
#include "ui_TransferManagerDelegateWidget.h"
#include "Utilities.h"
#include <TokenParserWidgetManager.h>

#include <QFileInfo>
#include <QLayout>
#include <QMouseEvent>
#include <QPainterPath>

constexpr uint PB_PRECISION = 1000;
// Kept for the reason before the Retry button may use the rest of the "Reason" column
constexpr int REASON_RESERVE_WIDTH = 45;
// Smallest small-dimension button in WidgetsComponentsStyleSheetsSizes.css:
// min-width 44px + padding-left 8px + padding-right 8px
constexpr int RETRY_MIN_WIDTH = 60;
const char* ACTION_BUTTONS_VISIBILITY = "action_visible";
const QString HOVER_TOKEN = QStringLiteral("surface-1");
const QString SELECTED_TOKEN = QStringLiteral("surface-2");
const QString CLEAR_CANCEL_ICON = QStringLiteral("x");

using namespace mega;

TransferManagerDelegateWidget::TransferManagerDelegateWidget(QWidget *parent) :
    TransferBaseDelegateWidget (parent),
    mUi (new Ui::TransferManagerDelegateWidget)
{
    mUi->setupUi(this);
    mUi->pbTransfer->setMaximum(PB_PRECISION);

    //For elided texts

    mUi->wTransferName->installEventFilter(this);

    mUi->lItemPausedQueued_1->installEventFilter(this);
    mUi->lItemFailed->installEventFilter(this);
    mUi->lItemPaused->installEventFilter(this);
    mUi->lRetryMsg->installEventFilter(this);
    mUi->lItemStatus->installEventFilter(this);
    mUi->lDone->installEventFilter(this);
    mUi->lTotal->installEventFilter(this);
    mUi->sStatus->installEventFilter(this);

    TokenParserWidgetManager::instance()->polish(this);
}

TransferManagerDelegateWidget::~TransferManagerDelegateWidget()
{
    delete mUi;
}

void TransferManagerDelegateWidget::updateTransferState()
{
    QIcon icon;
    QString speedString;
    QString pauseResumeTooltip;
    QString cancelClearTooltip;
    bool showTPauseResume(true);
    bool showTCancelClear(true);
    QString timeString;
    QString timeTooltip;
    QString statusString;

    auto state = getData()->getState();

    // Set values according to transfer state
    switch (state)
    {
        case TransferData::TRANSFER_ACTIVE:
        {
            if (getData()->mTransferredBytes == 0)
            {
                statusString = getState(TRANSFER_STATES::STATE_STARTING);
            }
            else
            {
                switch (getData()->mType)
                {
                    case TransferData::TRANSFER_DOWNLOAD:
                    case TransferData::TRANSFER_LTCPDOWNLOAD:
                    {
                        statusString = getState(TRANSFER_STATES::STATE_DOWNLOADING);
                        break;
                    }
                    case TransferData::TRANSFER_UPLOAD:
                    {
                        statusString = getState(TRANSFER_STATES::STATE_UPLOADING);
                        break;
                    }
                    default:
                    {
                        statusString = getState(TRANSFER_STATES::STATE_SYNCING);
                        break;
                    }
                }
            }

            if(stateHasChanged())
            {
                mPauseResumeTransferDefaultIconName =
                    QLatin1String(":/pause_small_thin_outline_button_outline");
                pauseResumeTooltip = MegaTransferView::pauseActionText(1); // Use singular form
                cancelClearTooltip = MegaTransferView::cancelActionText(1); // Use singular form
                mUi->wProgressBar->setVisible(true);
                mUi->sStatus->setCurrentWidget(mUi->pActive);
            }

            timeString = getData()->mSpeed == 0 ?
                             timeString
                           : Utilities::getTimeString(getData()->mRemainingTime);

            if(getData()->mTotalSize == getData()->mTransferredBytes)
            {
                speedString = QString::fromUtf8("…");
            }
            else
            {
                speedString = Utilities::getSizeString(getData()->mSpeed)
                        + QLatin1String("/s");
            }

            break;
        }
        case TransferData::TRANSFER_PAUSED:
        {
            if(stateHasChanged())
            {
                mPauseResumeTransferDefaultIconName =
                    QLatin1String(":/play_small_thin_outline_button_outline");
                pauseResumeTooltip = MegaTransferView::resumeActionText(1); // Use singular form
                cancelClearTooltip = MegaTransferView::cancelActionText(1); // Use singular form
                mUi->wProgressBar->setVisible(true);

                if (getData()->mTransferredBytes != 0)
                {
                    mUi->lItemPaused->setText(getState(TRANSFER_STATES::STATE_PAUSED));
                    mUi->lItemPaused->setToolTip(getState(TRANSFER_STATES::STATE_PAUSED));
                    mUi->sStatus->setCurrentWidget(mUi->pPaused);
                }
                else
                {
                    mUi->lItemPausedQueued_1->setText(getState(TRANSFER_STATES::STATE_PAUSED));
                    mUi->lItemPausedQueued_2->setText(
                        getState(TRANSFER_STATES::STATE_INQUEUE_PARENTHESIS));
                    mUi->lItemPausedQueued_1->setToolTip(getState(TRANSFER_STATES::STATE_PAUSED));
                    mUi->lItemPausedQueued_2->setToolTip(
                        getState(TRANSFER_STATES::STATE_INQUEUE_PARENTHESIS));
                    mUi->sStatus->setCurrentWidget(mUi->pPausedQueued);
                }
            }

            speedString = QString::fromUtf8("…");

            break;
        }
        case TransferData::TRANSFER_QUEUED:
        {
            if(stateHasChanged())
            {
                mPauseResumeTransferDefaultIconName =
                    QLatin1String(":/pause_small_thin_outline_button_outline");
                pauseResumeTooltip = MegaTransferView::pauseActionText(1); // Use singular form
                cancelClearTooltip = MegaTransferView::cancelActionText(1); // Use singular form
                mUi->wProgressBar->setVisible(true);
                mUi->sStatus->setCurrentWidget(mUi->pQueued);

                if (getData()->mErrorCode == MegaError::API_EOVERQUOTA)
                {
                    QString retryMsg(getData()->mErrorValue ?
                                         getState(TRANSFER_STATES::STATE_OUT_OF_TRANSFER_QUOTA) :
                                         getState(TRANSFER_STATES::STATE_OUT_OF_STORAGE_SPACE));
                    mUi->lRetryMsg->setText(retryMsg);
                    mUi->lRetryMsg->setToolTip(retryMsg);
                    mUi->sStatus->setCurrentWidget(mUi->pRetry);
                }
                else
                {
                    mUi->lItemQueued->setText(getState(TRANSFER_STATES::STATE_INQUEUE));
                    mUi->lItemQueued->setToolTip(getState(TRANSFER_STATES::STATE_INQUEUE));
                    mUi->lRetryMsg->setText(getState(TRANSFER_STATES::STATE_RETRY));
                    mUi->lRetryMsg->setToolTip(getState(TRANSFER_STATES::STATE_RETRY));
                }
            }

            break;
        }
        case TransferData::TRANSFER_CANCELLED:
        {
            //Cancelled transfers are immediately removed from the model
            break;
        }
        case TransferData::TRANSFER_COMPLETING:
        {
            statusString = getState(TRANSFER_STATES::STATE_COMPLETING);

            if(stateHasChanged())
            {
                showTPauseResume = false;
                showTCancelClear = false;
                mUi->wProgressBar->setVisible(true);
                mUi->sStatus->setCurrentWidget(mUi->pActive);
                mPauseResumeTransferDefaultIconName.clear();
            }

            speedString = QString::fromUtf8("…");

            break;
        }
        case TransferData::TRANSFER_FAILED:
        {
            if(stateHasChanged())
            {
                mPauseResumeTransferDefaultIconName.clear();
                mUi->sStatus->setCurrentWidget(mUi->pFailed);
                mUi->tItemRetry->setVisible(getData()->canBeRetried());
                mUi->tItemRetry->setToolTip(getState(TRANSFER_STATES::STATE_RETRY));
                mUi->wProgressBar->setVisible(false);
                cancelClearTooltip = MegaTransferView::cancelActionText(1); // Use singular form
                showTPauseResume = false;
            }

            // Deliberately outside the state guard: switching tab changes both the width
            // of the "Reason" column and which text the reason shows, while the transfer
            // stays FAILED. Row widgets are pooled and reused, so anything skipped here
            // keeps whatever the previous tab left on the widget - which is how the
            // button ended up pinned to the Failed tab's width on a narrow tab.
            mFailedReason = (mColumnManager && mColumnManager->getCurrentTab() ==
                                                   TransfersWidget::TM_TAB::FAILED_TAB) ?
                                getErrorText() :
                                getState(TRANSFER_STATES::STATE_FAILED);
            mUi->lItemFailed->setToolTip(getErrorText());

            adjustFailedStatus();
            if (auto* failedLayout = mUi->cFailed->layout())
            {
                failedLayout->activate();
            }

            const auto dateTime = getData()->getFinishedDateTime();
            timeString = MegaSyncApp->getFormattedDateByCurrentLanguage(dateTime, QLocale::FormatType::ShortFormat);

            timeTooltip = getData()->getFullFormattedFinishedTime();
            speedString = QString::fromUtf8("…");

            break;
        }
        case TransferData::TRANSFER_RETRYING:
        {
            statusString = getState(TRANSFER_STATES::STATE_RETRYING);

            if(stateHasChanged())
            {
                mPauseResumeTransferDefaultIconName =
                    QLatin1String(":/pause_small_thin_outline_button_outline");
                pauseResumeTooltip = MegaTransferView::pauseActionText(1); // Use singular form
                cancelClearTooltip = MegaTransferView::cancelActionText(1); // Use singular form
                mUi->lItemStatus->setToolTip(getErrorText());
                mUi->sStatus->setCurrentWidget(mUi->pActive);
            }

            if(getData()->mErrorCode == MegaError::API_EOVERQUOTA)
            {
                QString retryMsg (getData()->mErrorValue ? getState(TRANSFER_STATES::STATE_OUT_OF_TRANSFER_QUOTA)
                                                    : getState(TRANSFER_STATES::STATE_OUT_OF_STORAGE_SPACE));
                mUi->lRetryMsg->setText(retryMsg);
                mUi->lRetryMsg->setToolTip(retryMsg);
                mUi->sStatus->setCurrentWidget(mUi->pRetry);
            }
            break;
        }
        case TransferData::TRANSFER_COMPLETED:
        {
            statusString = getState(TRANSFER_STATES::STATE_COMPLETED);

            if(stateHasChanged())
            {
                cancelClearTooltip = MegaTransferView::clearActionText(1); //Use singular form
                showTPauseResume = false;
                mUi->wProgressBar->setVisible(false);
                mPauseResumeTransferDefaultIconName.clear();

                mUi->sStatus->setCurrentWidget(mUi->pActive);
            }
            speedString = Utilities::getSizeString(getData()->mSpeed) + QLatin1String("/s");
            auto dateTime = getData()->getFinishedDateTime();
            timeString = MegaSyncApp->getFormattedDateByCurrentLanguage(dateTime, QLocale::FormatType::ShortFormat);

            timeTooltip = getData()->getFullFormattedFinishedTime();
            break;
        }
        default:
        break;
    }

    if(stateHasChanged())
    {
        // Pause/Resume button
        if (showTPauseResume)
        {
            icon = Utilities::getCachedPixmap(mPauseResumeTransferDefaultIconName);
            mUi->tPauseResumeTransfer->setIcon(icon);
            mUi->tPauseResumeTransfer->setToolTip(pauseResumeTooltip);
        }
        mUi->tPauseResumeTransfer->setProperty(ACTION_BUTTONS_VISIBILITY, showTPauseResume);

        // Cancel/Clear Button
        if ((getData()->mType & TransferData::TRANSFER_SYNC)
                && !(getData()->getState() & TransferData::TRANSFER_COMPLETED))
        {
            showTCancelClear = false;
        }
        if (showTCancelClear)
        {
            mUi->tCancelClearTransfer->setToolTip(cancelClearTooltip);
        }
        mUi->tCancelClearTransfer->setProperty(ACTION_BUTTONS_VISIBILITY, showTCancelClear);

        // Show in folder / Get link are decided in render(), once the row is hovered or
        // selected, because checking the node ownership goes through the SDK
        mQuickActionsResolved = false;

        mUi->lDone->setVisible(!(getData()->getState() & TransferData::FINISHED_STATES_MASK));

        //Update action icons (for example, when the transfer changes from active to completed)
        mouseHoverTransfer(false, QPoint(0,0));
        invalidateHover();
    }

    //Status
    mUi->lItemStatus->setText(statusString);
    mUi->lItemStatus->setToolTip(statusString);

    // Done label
    auto transferedB (getData()->mTransferredBytes);
    auto totalB (getData()->mTotalSize);

    auto sizes = Utilities::getProgressSizes(transferedB, totalB);

    mUi->lDone->setText(sizes.transferredBytes + QLatin1String(" ") + QLatin1String("/"));
    mUi->lTotal->setText(QLatin1String(" ") + sizes.totalBytes + QLatin1String(" ") + sizes.units);

    // Progress bar
    int permil = getData()->getState() & (TransferData::TRANSFER_COMPLETED | TransferData::TRANSFER_COMPLETING) ?
                     PB_PRECISION
                   : totalB > 0 ? Utilities::partPer(transferedB, totalB, PB_PRECISION)
                                : 0;
    mUi->pbTransfer->setValue(permil);

    // Speed
    mUi->bItemSpeed->setText(speedString);

    // Remaining or finished time
    mUi->lItemTime->setText(timeString);
    mUi->lItemTime->setToolTip(timeTooltip);

    mUi->bItemSpeed->setVisible(mColumnManager->getCurrentTab() !=
                                TransfersWidget::TM_TAB::FAILED_TAB);
    mUi->lItemTime->setVisible(mColumnManager->getCurrentTab() !=
                               TransfersWidget::TM_TAB::FAILED_TAB);

    mUi->lSyncIcon->setVisible(getData()->isSyncTransfer());
}

void TransferManagerDelegateWidget::setFileNameAndType()
{
    // Update members
    QIcon icon;
    // File type icon
    icon = Utilities::getCachedPixmap(
        Utilities::getExtensionPixmapName(getData()->mFilename, Utilities::AttributeType::MEDIUM));
    mUi->tFileType->setIcon(icon);

    // File name
    mUi->lTransferName->setToolTip(getData()->mFilename.toHtmlEscaped());
    adjustFileName();
}

void TransferManagerDelegateWidget::setType()
{
    QString icon;

    auto transferType = getData()->mType;

    if(transferType & TransferData::TRANSFER_DOWNLOAD || transferType & TransferData::TRANSFER_LTCPDOWNLOAD)
    {
        icon =
            Utilities::getPixmapName(QLatin1String("down_arrow"), Utilities::AttributeType::NONE);
    }
    else if(transferType & TransferData::TRANSFER_UPLOAD)
    {
        icon = Utilities::getPixmapName(QLatin1String("up_arrow"), Utilities::AttributeType::NONE);
    }

    mUi->bItemSpeed->setIcon(QIcon(icon));
}

void TransferManagerDelegateWidget::adjustFileName()
{
    mUi->lTransferName->setText(mUi->lTransferName->fontMetrics()
                                .elidedText(getData()->mFilename, Qt::ElideMiddle,
                                           getNameAvailableSize(mUi->wTransferName, mUi->lSyncIcon, mUi->nameSpacer)));
    mUi->lTransferName->adjustSize();
    mUi->lTransferName->parentWidget()->layout()->activate();
}

int TransferManagerDelegateWidget::failedContentWidth() const
{
    auto* failedLayout = mUi->cFailed->layout();
    if (!failedLayout)
    {
        return 0;
    }

    // Measured from the column itself, never from cFailed: on a tab change the column is
    // resized first and cFailed only catches up on the next layout pass, so reading its
    // width here would size the row for the tab we just left.
    int available = mUi->sStatus->width();
    if (auto* pageLayout = mUi->pFailed->layout())
    {
        const QMargins pageMargins(pageLayout->contentsMargins());
        available -= pageMargins.left() + pageMargins.right();
    }

    const QMargins margins(failedLayout->contentsMargins());
    // One spacing only: the trailing spacer is a QSpacerItem, and QBoxLayout adds no
    // spacing next to items whose isEmpty() is true (QBoxLayoutPrivate::setupGeom).
    return available - margins.left() - margins.right() - failedLayout->spacing();
}

void TransferManagerDelegateWidget::adjustFailedStatus()
{
    // Always start from the full text. The size hint of an elided text is smaller, so
    // reading it back would hand the button a narrower width, which would elide further,
    // shrinking it a little on every layout pass until only an ellipsis was left.
    const QString retryText(getState(TRANSFER_STATES::STATE_RETRY));
    mUi->tItemRetry->setText(retryText);

    // Drives the QSS "short"/min-width property behind the size hint, and normally only
    // runs one paint later, inside the button paintEvent. Called with the full text in
    // place, so the flag never reflects an elided string.
    ButtonUtilities::checkMinWidth(mUi->tItemRetry);

    const int needed = mUi->tItemRetry->sizeHint().width();

    // Cap the button at what the column can spare once the reason keeps its reserve, so a
    // long translation elides instead of overflowing. On the Failed tab the column is
    // expanded over the hidden Speed and Time ones, so the cap lands above what any
    // translation needs and nothing elides there.
    const int cap = qMax(RETRY_MIN_WIDTH, failedContentWidth() - REASON_RESERVE_WIDTH);
    const int width = qMin(needed, cap);

    // Pin it, so the elided text set below cannot feed back into the layout.
    mUi->tItemRetry->setFixedWidth(width);

    if (needed > width)
    {
        // QPushButton does not elide: CE_PushButtonLabel draws the text with
        // drawItemText(), so anything wider than the button is clipped mid-glyph.
        const QFontMetrics metrics(mUi->tItemRetry->fontMetrics());
        // Exact QSS padding: in this branch "needed" is past the cap, hence past the QSS
        // min-width, so the hint is the text plus the padding and nothing else.
        const int chrome = needed - metrics.horizontalAdvance(retryText);
        mUi->tItemRetry->setText(metrics.elidedText(retryText, Qt::ElideRight, width - chrome));
    }

    adjustFailedReason(failedContentWidth() - width);
}

void TransferManagerDelegateWidget::adjustFailedReason(int available)
{
    // Elide from the stored reason, never from the label text: re-eliding an already
    // elided string keeps shortening it, and it would never come back when the column
    // grows again on the Failed tab.
    mUi->lItemFailed->setText(mUi->lItemFailed->fontMetrics().elidedText(mFailedReason,
                                                                         Qt::ElideMiddle,
                                                                         qMax(0, available)));
}

void TransferManagerDelegateWidget::setColumnManager(
    QPointer<TransferWidgetColumnsManager> columnManager)
{
    mColumnManager = columnManager;

    TransferWidgetColumnsManager::ColumnsWidget info;
    info.insert(TransferWidgetColumnsManager::Columns::NAME, mUi->wName);
    info.insert(TransferWidgetColumnsManager::Columns::SIZE, mUi->wSize);
    info.insert(TransferWidgetColumnsManager::Columns::SPEED, mUi->cSpeedItem);
    info.insert(TransferWidgetColumnsManager::Columns::STATUS, mUi->sStatus);
    info.insert(TransferWidgetColumnsManager::Columns::TIME, mUi->lItemTime);
    info.insert(TransferWidgetColumnsManager::Columns::CLEAR_CANCEL, mUi->wClearCancel);
    info.insert(TransferWidgetColumnsManager::Columns::PAUSE_RESUME, mUi->wPauseResume);
    info.insert(TransferWidgetColumnsManager::Columns::SHOW_IN_FOLDER, mUi->wShowInFolder);

    mColumnManager->addColumnsWidget(this, info);
}

TransferBaseDelegateWidget::ActionHoverType TransferManagerDelegateWidget::mouseHoverTransfer(bool isHover, const QPoint &pos)
{
    bool update(false);
    ActionHoverType hoverType(ActionHoverType::NONE);

    if(!getData())
    {
        return hoverType;
    }

    if (isHover)
    {
        bool inCancelClear = isMouseHoverInAction(mUi->tCancelClearTransfer, pos);

        update = setActionTransferIcon(mUi->tCancelClearTransfer,
                                       CLEAR_CANCEL_ICON,
                                       inCancelClear ? ACTION_HOVER_TOKEN : ACTION_TOKEN);

        bool inPauseResume = isMouseHoverInAction(mUi->tPauseResumeTransfer, pos);
        bool inRetry = isMouseHoverInAction(mUi->tItemRetry, pos);
        bool inShowInFolder = isMouseHoverInAction(mUi->tShowInFolderTransfer, pos);
        bool inGetLink = isMouseHoverInAction(mUi->tGetLinkTransfer, pos);

        if(getData())
        {
            auto hoverPauseResume =
                getData()->getState() == TransferData::TransferState::TRANSFER_PAUSED ?
                    QString::fromLatin1(":/play_small_thin_outline_button_outline_hover") :
                    QString::fromLatin1(":/pause_small_thin_outline_button_outline_hover");
            update |= setActionTransferIcon(mUi->tPauseResumeTransfer,
                                            inPauseResume ? hoverPauseResume :
                                                            mPauseResumeTransferDefaultIconName);
        }

        if (mQuickActionsResolved && getData()->isCompleted())
        {
            // The local file may have been deleted or moved, and the node removed
            // from the cloud, since the row was completed: re-check both when the
            // hover starts, not on every mouse move
            if (!mIsHover)
            {
                update |= refreshShowInFolderAction();
                update |= refreshGetLinkAction();
            }

            // Same feedback as Pause/Clear: the hovered action takes the hover color
            update |= setActionTransferIcon(mUi->tShowInFolderTransfer,
                                            mShowInFolderIconName,
                                            inShowInFolder ? ACTION_HOVER_TOKEN : ACTION_TOKEN);
            update |= setActionTransferIcon(mUi->tGetLinkTransfer,
                                            GET_LINK_ICON,
                                            inGetLink ? ACTION_HOVER_TOKEN : ACTION_TOKEN);
        }

        if (inCancelClear || inPauseResume || inRetry || inShowInFolder || inGetLink)
        {
            hoverType = ActionHoverType::HOVER_ENTER;
        }
        else if(update)
        {
            hoverType = ActionHoverType::HOVER_LEAVE;
        }
    }
    else
    {
        update = setActionTransferIcon(mUi->tCancelClearTransfer, CLEAR_CANCEL_ICON, ACTION_TOKEN);
        update |=
            setActionTransferIcon(mUi->tPauseResumeTransfer, mPauseResumeTransferDefaultIconName);

        if (mQuickActionsResolved && getData()->isCompleted())
        {
            update |= setActionTransferIcon(mUi->tShowInFolderTransfer,
                                            mShowInFolderIconName,
                                            ACTION_TOKEN);
            update |= setActionTransferIcon(mUi->tGetLinkTransfer, GET_LINK_ICON, ACTION_TOKEN);
        }

        if(update)
        {
            hoverType = ActionHoverType::HOVER_LEAVE;
        }
    }

    mIsHover = isHover;

    return hoverType;
}

void TransferManagerDelegateWidget::render(const QStyleOptionViewItem& option,
                                           QPainter* painter,
                                           const QRegion& sourceRegion)
{
    bool isDragging(false);
    static QColor hoverColor = TokenParserWidgetManager::instance()->getColor(HOVER_TOKEN);
    static QColor selectColor = TokenParserWidgetManager::instance()->getColor(SELECTED_TOKEN);
    static auto theme = ThemeManager::instance()->currentColorScheme();
    if (theme != ThemeManager::instance()->currentColorScheme())
    {
        theme = ThemeManager::instance()->currentColorScheme();
        hoverColor = TokenParserWidgetManager::instance()->getColor(HOVER_TOKEN);
        selectColor = TokenParserWidgetManager::instance()->getColor(SELECTED_TOKEN);
    }

    bool showButtons = false;
    auto view = dynamic_cast<MegaTransferView*>(parent());
    if (view)
    {
        isDragging = view->state() == MegaTransferView::DraggingState;
    }

    if (option.state & (QStyle::State_MouseOver | QStyle::State_Selected))
    {
        QPainterPath path;
        painter->setRenderHint(QPainter::Antialiasing, true);
        path.addRoundedRect(
            QRectF(12.0, 4.0, option.rect.width() - 24.0, option.rect.height() - 8.0),
            4,
            4);

        QPen pen;

        if (option.state & QStyle::State_Selected)
        {
            pen.setColor(selectColor);
            painter->fillPath(path, selectColor);
            showButtons = true;
        }
        else
        {
            if (option.state & QStyle::State_MouseOver)
            {
                pen.setColor(hoverColor);
                painter->fillPath(path, hoverColor);
                showButtons = true;
            }
            else if (option.state & QStyle::State_Selected)
            {
                showButtons = true;
                auto painterWidget = dynamic_cast<QWidget*>(painter->device());

                if (isDragging && painterWidget)
                {
                    painter->setOpacity(0.25);
                }
                else
                {
                    pen.setColor(hoverColor);
                    painter->fillPath(path, selectColor);
                }
            }
        }

        if (pen != QPen())
        {
            painter->setPen(pen);
            painter->drawPath(path);
        }
    }

    mUi->tCancelClearTransfer->setVisible(
        showButtons && mUi->tCancelClearTransfer->property(ACTION_BUTTONS_VISIBILITY).toBool());
    mUi->tPauseResumeTransfer->setVisible(
        showButtons && mUi->tPauseResumeTransfer->property(ACTION_BUTTONS_VISIBILITY).toBool());

    // Show in folder / Get link act on this row only, so with several rows selected the
    // row keeps just Clear and leaves the per-row actions to the context menu
    const bool showQuickActions = showButtons && !(view && view->hasMultipleRowsSelected());
    if (showQuickActions)
    {
        resolveQuickActions();
    }
    mUi->tShowInFolderTransfer->setVisible(
        showQuickActions &&
        mUi->tShowInFolderTransfer->property(ACTION_BUTTONS_VISIBILITY).toBool());
    mUi->tGetLinkTransfer->setVisible(
        showQuickActions && mUi->tGetLinkTransfer->property(ACTION_BUTTONS_VISIBILITY).toBool());

    TransferBaseDelegateWidget::render(option, painter, sourceRegion);
}

void TransferManagerDelegateWidget::resolveQuickActions()
{
    if (mQuickActionsResolved || !getData())
    {
        return;
    }
    mQuickActionsResolved = true;

    const bool isCompleted = getData()->isCompleted();
    mUi->tShowInFolderTransfer->setProperty(ACTION_BUTTONS_VISIBILITY, isCompleted);
    mUi->tGetLinkTransfer->setProperty(ACTION_BUTTONS_VISIBILITY, false);

    if (isCompleted)
    {
        setActionTransferIcon(mUi->tGetLinkTransfer, GET_LINK_ICON, ACTION_TOKEN);
        mUi->tGetLinkTransfer->setToolTip(InfoDialogTransferDelegateWidget::copyLinkTooltipText());
        refreshShowInFolderAction();
        refreshGetLinkAction();
    }
}

bool TransferManagerDelegateWidget::refreshGetLinkAction()
{
    // A link needs a node the account owns: incoming shares and removed nodes
    // have none to share, which is the same rule the transfers list of the main
    // dialog applies
    const bool canGetLink = getData()->isCompleted() && getData()->isPublicNode();
    if (mUi->tGetLinkTransfer->property(ACTION_BUTTONS_VISIBILITY).toBool() == canGetLink)
    {
        return false;
    }
    mUi->tGetLinkTransfer->setProperty(ACTION_BUTTONS_VISIBILITY, canGetLink);
    return true;
}

bool TransferManagerDelegateWidget::refreshShowInFolderAction()
{
    const bool fileExists = QFileInfo::exists(getData()->path());
    mShowInFolderIconName = fileExists ? SHOW_IN_FOLDER_ICON : MISSING_FILE_ICON;
    mUi->tShowInFolderTransfer->setToolTip(
        fileExists ? InfoDialogTransferDelegateWidget::showInFolderTooltipText() :
                     InfoDialogTransferDelegateWidget::deletedOrMovedFileTooltipText());
    return setActionTransferIcon(mUi->tShowInFolderTransfer, mShowInFolderIconName, ACTION_TOKEN);
}

void TransferManagerDelegateWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    emit openTransfer();

    TransferBaseDelegateWidget::mouseDoubleClickEvent(event);
}

bool TransferManagerDelegateWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && getData())
    {
        if(watched == mUi->wTransferName)
        {
           adjustFileName();
        }
        else if(watched == mUi->lItemPausedQueued_1)
        {
            mUi->lItemPausedQueued_1->setText(mUi->lItemPausedQueued_1->fontMetrics().elidedText(mUi->lItemPausedQueued_1->text(), Qt::ElideMiddle,mUi->lItemPausedQueued_1->width()
                                          ));

            mUi->lItemPausedQueued_2->setText(mUi->lItemPausedQueued_2->fontMetrics().elidedText(
                mUi->lItemPausedQueued_2->text(),
                Qt::ElideMiddle,
                mUi->lItemPausedQueued_2->width()));
        }
        else if(watched == mUi->lItemFailed)
        {
            adjustFailedReason(mUi->lItemFailed->width());
        }
        // Adapt manually stack page (just failed as, for the moment, is the only one bigger than
        // its original size)
        else if (watched == mUi->sStatus)
        {
            mUi->pFailed->setFixedWidth(mUi->sStatus->width());

            // The column changed width, so the room the reason and the button may take
            // changed with it. Not watching the button itself: its width is set here, so
            // reacting to that would just re-enter this on every pass.
            if (mUi->sStatus->currentWidget() == mUi->pFailed)
            {
                adjustFailedStatus();
            }
        }
        else if(auto label = dynamic_cast<QWidget*>(watched))
        {
            QString text = label->property("text").toString();

            label->setProperty("text", label->fontMetrics()
                               .elidedText(text, Qt::ElideMiddle,
                                          label->contentsRect().width()));
        }
    }

    return TransferBaseDelegateWidget::eventFilter(watched, event);
}

void TransferManagerDelegateWidget::reset()
{
    mPauseResumeTransferDefaultIconName.clear();
    mFailedReason.clear();
    mQuickActionsResolved = false;
    mIsHover = false;
    mShowInFolderIconName.clear();
    TransferBaseDelegateWidget::reset();
}

void TransferManagerDelegateWidget::on_tPauseResumeTransfer_clicked()
{
    emit pauseResumeTransfer();
}

void TransferManagerDelegateWidget::on_tCancelClearTransfer_clicked()
{
    emit cancelClearTransfer(getData()->isFinished());
}

void TransferManagerDelegateWidget::on_tItemRetry_clicked()
{
    emit retryTransfer();
}

void TransferManagerDelegateWidget::on_tShowInFolderTransfer_clicked()
{
    if (isDataStillValid())
    {
        emit showInFolderTransfer();
    }
}

void TransferManagerDelegateWidget::on_tGetLinkTransfer_clicked()
{
    if (!isDataStillValid())
    {
        return;
    }

    // The node may have been removed while the pointer rested on the row, where the
    // hover re-check does not run: never request a link for a node that is gone
    refreshGetLinkAction();
    if (mUi->tGetLinkTransfer->property(ACTION_BUTTONS_VISIBILITY).toBool())
    {
        emit getLinkTransfer();
    }
}
