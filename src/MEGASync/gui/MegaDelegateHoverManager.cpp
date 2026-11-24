#include "MegaDelegateHoverManager.h"

#include <QApplication>
#include <QChildEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <QWheelEvent>

MegaDelegateHoverManager::MegaDelegateHoverManager():
    mView(nullptr)
{
    // The hover is refreshed once the view has processed what triggered it (scroll, model
    // change), and only once for all the changes notified in the same event loop iteration
    mRefreshTimer.setSingleShot(true);
    mRefreshTimer.setInterval(0);
    connect(&mRefreshTimer, &QTimer::timeout, this, &MegaDelegateHoverManager::refresh);
}

void MegaDelegateHoverManager::setView(QAbstractItemView *view)
{
    if(mView)
    {
        mView->viewport()->removeEventFilter(this);
    }

    for (const auto& connection: std::as_const(mViewConnections))
    {
        disconnect(connection);
    }
    mViewConnections.clear();
    mRefreshTimer.stop();
    mMouseInViewport = false;
    setCurrentIndex(QModelIndex());

    mView = view;
    mView->setMouseTracking(true);
    mView->viewport()->installEventFilter(this);

    // The rows move under the mouse when the view is scrolled (wheel, keyboard, scroll bar
    // range change...), without any mouse event
    const auto scrollBars = {mView->verticalScrollBar(), mView->horizontalScrollBar()};
    for (auto scrollBar: scrollBars)
    {
        if (scrollBar)
        {
            mViewConnections.append(connect(scrollBar,
                                            &QAbstractSlider::valueChanged,
                                            this,
                                            &MegaDelegateHoverManager::scheduleRefresh));
        }
    }

    updateModelConnections();
}

bool MegaDelegateHoverManager::eventFilter(QObject *watched, QEvent *event)
{
    if (event)
    {
        // The model of the view can be set or replaced after setView
        updateModelConnections();

        if(auto mouseEvent = dynamic_cast<QMouseEvent*>(event))
        {
            mLastMousePos = mouseEvent->pos();
            mMouseInViewport = true;

            auto index = mView->indexAt(mouseEvent->pos());

            if(mCurrentIndex.row() != index.row()
                    || mCurrentIndex.parent() != index.parent())
            {
                sendEvent(MegaDelegateHoverEvent::Leave);
                setCurrentIndex(index);
                sendEvent(MegaDelegateHoverEvent::Enter);
            }

            sendEvent(MegaDelegateHoverEvent::MouseMove, mouseEvent->pos());
        }
        else
        {
            if(event->type() == QEvent::Enter)
            {
                if(auto enterEvent = dynamic_cast<QEnterEvent*>(event))
                {
                    mLastMousePos = enterEvent->position().toPoint();
                    mMouseInViewport = true;
                    setCurrentIndex(mView->indexAt(mLastMousePos));
                    sendEvent(MegaDelegateHoverEvent::Enter);
                }
            }
            else if(event->type() == QEvent::Leave || event->type() == QEvent::Wheel)
            {
                sendEvent(MegaDelegateHoverEvent::Leave);
                setCurrentIndex(QModelIndex());

                if (event->type() == QEvent::Leave)
                {
                    mMouseInViewport = false;
                }
                else
                {
                    // The mouse is still over the view: hover the row scrolled under it
                    mLastMousePos = static_cast<QWheelEvent*>(event)->position().toPoint();
                    mMouseInViewport = true;
                    scheduleRefresh();
                }
            }
            else if(event->type() == QEvent::ChildAdded)
            {
                if(auto childEvent = dynamic_cast<QChildEvent*>(event))
                {
                    if(auto editor = dynamic_cast<QWidget*>(childEvent->child()))
                    {
                        editor->setMouseTracking(true);
                    }
                }
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void MegaDelegateHoverManager::setCurrentIndex(const QModelIndex& index)
{
    mCurrentIndex = index;
    mCurrentRow = index.row();
    mCurrentColumn = index.column();
    mCurrentParent = index.parent();
}

void MegaDelegateHoverManager::sendEvent(QEvent::Type eventType, const QPoint& point)
{
    sendEvent(mCurrentIndex, eventType, point);
}

void MegaDelegateHoverManager::sendEvent(const QModelIndex& index,
                                         QEvent::Type eventType,
                                         const QPoint& point)
{
    if (index.row() >= 0)
    {
        auto delegate = mView->itemDelegateForColumn(index.column());
        if(!delegate)
        {
            delegate = mView->itemDelegate();
        }

        if(delegate)
        {
            auto hoverEvent = new MegaDelegateHoverEvent(eventType);
            hoverEvent->setIndex(index);
            hoverEvent->setRect(mView->visualRect(index));
            if (!point.isNull())
            {
                hoverEvent->setMousePos(point - hoverEvent->rect().topLeft());
            }

            QApplication::postEvent(delegate, hoverEvent);
        }
    }
}

void MegaDelegateHoverManager::updateModelConnections()
{
    auto model = mView ? mView->model() : nullptr;
    if (model == mModel)
    {
        return;
    }

    for (const auto& connection: std::as_const(mModelConnections))
    {
        disconnect(connection);
    }
    mModelConnections.clear();

    mModel = model;
    if (!mModel)
    {
        return;
    }

    // The row under the mouse changes when rows are added, removed or sorted, without any
    // mouse event
    const auto schedule = [this]()
    {
        scheduleRefresh();
    };
    mModelConnections = {
        connect(mModel, &QAbstractItemModel::rowsInserted, this, schedule),
        connect(mModel, &QAbstractItemModel::rowsRemoved, this, schedule),
        connect(mModel, &QAbstractItemModel::rowsMoved, this, schedule),
        connect(mModel, &QAbstractItemModel::layoutChanged, this, schedule),
        connect(mModel, &QAbstractItemModel::modelReset, this, schedule),
        // What a row shows on hover can depend on its data (e.g. a transfer that finishes)
        connect(mModel,
                &QAbstractItemModel::dataChanged,
                this,
                [this](const QModelIndex& topLeft, const QModelIndex& bottomRight)
                {
                    if (mCurrentIndex.isValid() && topLeft.parent() == mCurrentIndex.parent() &&
                        topLeft.row() <= mCurrentIndex.row() &&
                        mCurrentIndex.row() <= bottomRight.row())
                    {
                        scheduleRefresh();
                    }
                })};
}

void MegaDelegateHoverManager::scheduleRefresh()
{
    // Nothing is hovered while the mouse is out of the view (the Leave event cleared it)
    if (mMouseInViewport && !mRefreshTimer.isActive())
    {
        mRefreshTimer.start();
    }
}

void MegaDelegateHoverManager::refresh()
{
    // Mouse events update the hover themselves, including while a button is pressed (drag,
    // selection)
    if (!mView || !mMouseInViewport || QGuiApplication::mouseButtons() != Qt::NoButton)
    {
        return;
    }

    updateModelConnections();

    const auto index = mView->indexAt(mLastMousePos);
    const bool sameItem =
        mCurrentIndex.row() == index.row() && mCurrentIndex.parent() == index.parent();

    // False when the hovered item has been moved to another row, or removed
    const bool sameRow = mCurrentRow == mCurrentIndex.row();

    if (!sameItem || !sameRow)
    {
        sendEvent(MegaDelegateHoverEvent::Leave);

        // The row the item was at is not hovered anymore either, unless it is the one now
        // under the mouse
        if (mModel && mCurrentRow >= 0 && !sameRow)
        {
            const auto previousRowIndex =
                mModel->index(mCurrentRow, mCurrentColumn, mCurrentParent);
            sendEvent(previousRowIndex, MegaDelegateHoverEvent::Leave, QPoint());
        }

        setCurrentIndex(index);
        sendEvent(MegaDelegateHoverEvent::Enter);
    }

    sendEvent(MegaDelegateHoverEvent::MouseMove, mLastMousePos);
}
