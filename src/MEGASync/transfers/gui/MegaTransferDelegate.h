#ifndef MEGATRANSFERDELEGATE_H
#define MEGATRANSFERDELEGATE_H

#include "TransfersModel.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QStyledItemDelegate>

class TransfersSortFilterProxyBaseModel;
class TransferBaseDelegateWidget;

class MegaTransferDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    MegaTransferDelegate(TransfersSortFilterProxyBaseModel* model,  QAbstractItemView* view);
    ~MegaTransferDelegate();

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override;

protected:
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override;

protected slots:
    void onHoverLeave(const QModelIndex& index, const QRect& rect);
    void onHoverEnter(const QModelIndex& index, const QRect& rect);
    void onHoverMove(const QModelIndex& index, const QRect& rect, const QPoint& point);

private:
    TransferBaseDelegateWidget* getTransferItemWidget(const QModelIndex& index,
                                                      const QSize& size) const;
    TransferBaseDelegateWidget* getHoverItemWidget(const QModelIndex& index,
                                                   const QSize& size) const;
    QAbstractButton* isButton(TransferBaseDelegateWidget* row, const QPoint& pos);

    TransfersSortFilterProxyBaseModel* mProxyModel;
    TransfersModel* mSourceModel;
    mutable QVector<TransferBaseDelegateWidget*> mTransferItems;
    QAbstractItemView* mView;
    // Last known position of the mouse in the viewport, valid while mMouseInViewport is true
    QPoint mMousePos;
    bool mMouseInViewport = false;
};

#endif // MEGATRANSFERDELEGATE_H
