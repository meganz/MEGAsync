#ifndef MEGADELEGATEHOVERMANAGER_H
#define MEGADELEGATEHOVERMANAGER_H

#include <QAbstractItemView>
#include <QEvent>
#include <QList>
#include <QMetaObject>
#include <QPointer>
#include <QStyledItemDelegate>
#include <QTimer>

class MegaDelegateHoverEvent : public QEvent
{
public:
    static constexpr QEvent::Type Enter = static_cast<QEvent::Type>(QEvent::User);
    static constexpr QEvent::Type Leave = static_cast<QEvent::Type>(QEvent::User + 1);
    static constexpr QEvent::Type MouseMove = static_cast<QEvent::Type>(QEvent::User + 2);

    MegaDelegateHoverEvent(QEvent::Type type):QEvent(type) {}

    QModelIndex index() const{return mIndex;}
    void setIndex(const QPersistentModelIndex &index){ mIndex = index;}

    QRect rect() const {return mRect;}
    void setRect(const QRect &rect) {mRect = rect;}

    QPoint mousePos() const {return mMousePos;}
    void setMousePos(const QPoint &mousePos) {mMousePos = mousePos;}

private:
    QPersistentModelIndex mIndex;
    QRect mRect;
    QPoint mMousePos;
};

class MegaDelegateHoverManager : public QObject
{
    Q_OBJECT

public:
    MegaDelegateHoverManager();
    void setView(QAbstractItemView* view);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QAbstractItemView* mView;
    QStyledItemDelegate* mDelegate;
    QPersistentModelIndex mCurrentIndex;
    // Position hovered when mCurrentIndex was set: mCurrentIndex follows its item when rows
    // are inserted, removed or sorted, while the delegates keep the hover state by row
    int mCurrentRow = -1;
    int mCurrentColumn = -1;
    QPersistentModelIndex mCurrentParent;
    // Last known position of the mouse in the viewport, valid while mMouseInViewport is true
    QPoint mLastMousePos;
    bool mMouseInViewport = false;
    QTimer mRefreshTimer;
    QPointer<QAbstractItemModel> mModel;
    QList<QMetaObject::Connection> mModelConnections;
    QList<QMetaObject::Connection> mViewConnections;

    void setCurrentIndex(const QModelIndex& index);
    void sendEvent(QEvent::Type eventType, const QPoint& point = QPoint());
    void sendEvent(const QModelIndex& index, QEvent::Type eventType, const QPoint& point);
    void updateModelConnections();
    void scheduleRefresh();
    void refresh();
};


#endif // MEGADELEGATEHOVERMANAGER_H
