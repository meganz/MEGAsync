#include "MegaTransferDelegate.h"

#include "MegaApplication.h"
#include "MegaDelegateHoverManager.h"
#include "TokenParserWidgetManager.h"
#include "TransferBaseDelegateWidget.h"
#include "TransfersModel.h"

#include <QEnterEvent>
#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSortFilterProxyModel>
#include <QToolTip>
#include <QWheelEvent>

using namespace mega;

MegaTransferDelegate::MegaTransferDelegate(TransfersSortFilterProxyBaseModel* model,  QAbstractItemView* view)
    : QStyledItemDelegate(view),
      mProxyModel (model),
      mSourceModel (qobject_cast<TransfersModel*>(
                        mProxyModel->sourceModel())),
      mView (view)
{
    // To know the row under the mouse when the rows are painted
    mView->viewport()->installEventFilter(this);
}

MegaTransferDelegate::~MegaTransferDelegate()
{
    qDeleteAll(mTransferItems);
}

void MegaTransferDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    auto row(index.row());

    if (index.isValid())
    {
        auto pos (option.rect.topLeft());
        auto height (option.rect.height());
        auto transferItem (qvariant_cast<TransferItem>(index.data(Qt::DisplayRole)));
        auto data = transferItem.getTransferData();

        TransferBaseDelegateWidget* w (getTransferItemWidget(index, option.rect.size()));
        if(!w)
        {
            return;
        }

#ifdef Q_OS_MACOS
        auto width = mView->width();
        width -= mView->contentsMargins().left();
        width -= mView->contentsMargins().right();
        if(mView->verticalScrollBar() && mView->verticalScrollBar()->isVisible())
        {
            width -= mView->verticalScrollBar()->width();
        }
#else
        auto width (option.rect.width());
#endif

        // Move if position changed
        if (w->pos() != pos)
        {
            w->move(pos);
        }

        // Resize if window resized
        if (w->width() != width)
        {
            w->resize(width, height);
        }

        if(data)
        {
            w->updateUi(data, row);

            // The widgets are shared between the rows and keep their hover state: set the one
            // of this row, the hover events can have been sent for a transfer that has been
            // moved to another row since (sorted when it finishes, rows added or removed...)
            const bool isHover = mMouseInViewport && option.rect.contains(mMousePos);
            w->setHover(isHover, isHover ? mMousePos - pos : QPoint());
        }

        painter->save();
        painter->translate(pos);
        w->render(option, painter, QRegion(0, 0, width, height));

        painter->restore();
    }
    else
    {
        QStyledItemDelegate::paint(painter, option, index);
    }
}

bool MegaTransferDelegate::event(QEvent *event)
{
    // The hover events are posted: the proxy can have started sorting or filtering in another
    // thread before they are delivered, and its rows must not be read until it finishes. The view
    // is hidden meanwhile: the hover is set again when the rows are painted or the mouse moves
    auto hoverEvent = dynamic_cast<MegaDelegateHoverEvent*>(event);
    if (hoverEvent && !mProxyModel->isWorking())
    {
        switch (static_cast<int>(hoverEvent->type()))
        {
            case MegaDelegateHoverEvent::MouseMove:
            {
                onHoverMove(hoverEvent->index(), hoverEvent->rect(), hoverEvent->mousePos());
                break;
            }
            case MegaDelegateHoverEvent::Leave:
            {
                onHoverLeave(hoverEvent->index(),hoverEvent->rect());
                break;
            }
            case MegaDelegateHoverEvent::Enter:
            {
                onHoverEnter(hoverEvent->index(), hoverEvent->rect());
                break;
            }
            default:
                break;
        }
    }

    return QStyledItemDelegate::event(event);
}

bool MegaTransferDelegate::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == mView->viewport())
    {
        switch (event->type())
        {
            case QEvent::Enter:
            {
                mMousePos = static_cast<QEnterEvent*>(event)->position().toPoint();
                mMouseInViewport = true;
                break;
            }
            case QEvent::MouseMove:
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            {
                mMousePos = static_cast<QMouseEvent*>(event)->pos();
                mMouseInViewport = true;
                break;
            }
            case QEvent::Wheel:
            {
                mMousePos = static_cast<QWheelEvent*>(event)->position().toPoint();
                mMouseInViewport = true;
                break;
            }
            case QEvent::Leave:
            // No Leave event is received when the window is hidden while the mouse is over the
            // view
            case QEvent::Hide:
            {
                mMouseInViewport = false;
                break;
            }
            default:
                break;
        }

        // The base class handles the events of the editors
        return false;
    }

    return QStyledItemDelegate::eventFilter(watched, event);
}

TransferBaseDelegateWidget *MegaTransferDelegate::getTransferItemWidget(const QModelIndex& index, const QSize& size) const
{
    TransferBaseDelegateWidget* item(nullptr);
    
    if(index.isValid())
    {
        auto nbRowsMaxInView(1);
        if(size.height() > 0)
        {
            nbRowsMaxInView = std::min(mView->height() / size.height() + 1, 60);
        }
        auto row (index.row() % nbRowsMaxInView);

        if(row >= mTransferItems.size())
        {
            item = mProxyModel->createTransferManagerItem(mView);
            TokenParserWidgetManager::instance()->applyCurrentTheme(item);
            // Setting again its own parent will tell the widget that the stylesheet needs to be
            // reloaded
            item->setParent(item->parentWidget(), item->windowFlags());

            // Refresh completely the widget
            item->show();
            TokenParserWidgetManager::instance()->polish(item);
            item->hide();

            mTransferItems.append(item);
        }
        else
        {
            item = mTransferItems.at(row);
        }

        item->setCurrentIndex(index);
    }
    
    return item;
}

QAbstractButton* MegaTransferDelegate::isButton(TransferBaseDelegateWidget* row, const QPoint& pos)
{
    auto w(row->childAt(pos));
    if (w)
    {
        return qobject_cast<QAbstractButton*>(w);
    }

    return nullptr;
}

bool MegaTransferDelegate::editorEvent(QEvent* event, QAbstractItemModel*,
                                        const QStyleOptionViewItem& option,
                                        const QModelIndex& index)
{

    //Process the event first to allow the view to select the item in case of mouseButtonRelease
    auto result = QStyledItemDelegate::editorEvent(event, mProxyModel, option, index);

    if (index.isValid())
    {
        switch (event->type())
        {
            case QEvent::MouseButtonRelease:
            {
                QMouseEvent* me = static_cast<QMouseEvent*>(event);
                if (me->button() == Qt::LeftButton)
                {
                    TransferBaseDelegateWidget* currentRow(
                        getTransferItemWidget(index, option.rect.size()));
                    if (currentRow)
                    {
                        if (auto button = isButton(currentRow, me->pos() - currentRow->pos()))
                        {
                            button->click();
                        }
                    }
                }
                break;
            }
            case QEvent::MouseButtonDblClick:
            {
                QMouseEvent* me = static_cast<QMouseEvent*>(event);
                if( me->button() == Qt::LeftButton )
                {
                    TransferBaseDelegateWidget* currentRow (getTransferItemWidget(index, option.rect.size()));
                    if (currentRow)
                    {
                        QApplication::postEvent(currentRow, me->clone());
                    }
                }
                break;
            }
            default:
                break;
        }
    }

    return result;
}

bool MegaTransferDelegate::helpEvent(QHelpEvent* event, QAbstractItemView* view,
                                      const QStyleOptionViewItem& option, const QModelIndex& index)
{
    if (event->type() == QEvent::ToolTip && index.isValid())
    {
        auto currentRow (getTransferItemWidget(index, option.rect.size()));
        auto widget (currentRow->childAt(event->pos() - currentRow->pos()));
        if (widget)
        {
            QToolTip::showText(event->globalPos(), widget->toolTip(), currentRow);
            return true;
        }
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

QSize MegaTransferDelegate::sizeHint(const QStyleOptionViewItem&,
                                      const QModelIndex&) const
{
    return QSize(772, 64);
}

TransferBaseDelegateWidget* MegaTransferDelegate::getHoverItemWidget(const QModelIndex& index,
                                                                     const QSize& size) const
{
    auto item(getTransferItemWidget(index, size));
    if (item)
    {
        // The widgets are shared between the rows, and the hover depends on the transfer they
        // show: the hover of a row can be updated before it has been painted with its transfer
        // (rows added, removed or sorted)
        auto data(qvariant_cast<TransferItem>(index.data(Qt::DisplayRole)).getTransferData());
        if (data)
        {
            item->updateUi(data, index.row());
        }
    }

    return item;
}

void MegaTransferDelegate::onHoverLeave(const QModelIndex& index, const QRect& rect)
{
    auto currentRow(getHoverItemWidget(index, rect.size()));
    if(currentRow)
    {
        currentRow->setHover(false, QPoint(), true);
        mView->viewport()->update(rect);
    }
}

void MegaTransferDelegate::onHoverEnter(const QModelIndex& index, const QRect& rect)
{
    auto currentRow(getHoverItemWidget(index, rect.size()));
    if(currentRow)
    {
        currentRow->setHover(true, QPoint(), true);
        mView->viewport()->update(rect);
    }
}

void MegaTransferDelegate::onHoverMove(const QModelIndex &index, const QRect &rect, const QPoint& pos)
{
    auto currentRow(getHoverItemWidget(index, rect.size()));
    if(currentRow)
    {
        auto hoverType = currentRow->setHover(true, pos, true);

        if(hoverType != TransferBaseDelegateWidget::ActionHoverType::NONE)
        {
            if(hoverType == TransferBaseDelegateWidget::ActionHoverType::HOVER_ENTER)
            {
                if (isButton(currentRow, pos))
                {
                    mView->setCursor(Qt::PointingHandCursor);
                }
            }
            else
            {
                if(mView->cursor() != Qt::ArrowCursor)
                {
                    mView->setCursor(Qt::ArrowCursor);
                }
            }

            // The rect is in viewport coordinates
            mView->viewport()->update(rect);
        }
        else
        {
            if(mView->cursor() != Qt::ArrowCursor)
            {
                mView->setCursor(Qt::ArrowCursor);
            }
        }
    }
}
