#ifndef TRANSFERMANAGERDELEGATEWIDGET_H
#define TRANSFERMANAGERDELEGATEWIDGET_H

#include "TransferBaseDelegateWidget.h"

#include <QDateTime>
#include <QPointer>
#include <QUrl>

namespace Ui {
class TransferManagerDelegateWidget;
}

class TransferWidgetColumnsManager;

class TransferManagerDelegateWidget : public TransferBaseDelegateWidget
{
    Q_OBJECT

public:
    explicit TransferManagerDelegateWidget(QWidget* parent = 0);
    ~TransferManagerDelegateWidget();

    ActionHoverType mouseHoverTransfer(bool isHover, const QPoint &pos) override;

    void render(const QStyleOptionViewItem &option, QPainter *painter, const QRegion &sourceRegion) override;

    void setColumnManager(QPointer<TransferWidgetColumnsManager> columnManager);

protected:
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void reset() override;

signals:
    void cancelClearTransfer(bool isClear);
    void pauseResumeTransfer();
    void openTransfer();
    void retryTransfer();
    void showInFolderTransfer();
    void getLinkTransfer();

private slots:
    void on_tPauseResumeTransfer_clicked();
    void on_tCancelClearTransfer_clicked();
    void on_tItemRetry_clicked();
    void on_tShowInFolderTransfer_clicked();
    void on_tGetLinkTransfer_clicked();

private:
    void updateTransferState() override;
    void setFileNameAndType() override;
    void setType() override;
    void setFileType(const QString& fileName);
    void adjustFileName();
    int failedContentWidth() const;
    void adjustFailedStatus();
    void adjustFailedReason(int available);

    bool setCancelClearTransferIcon(const QString &name);
    bool setPauseResumeTransferIcon(const QString &name);

    void resolveQuickActions();
    bool refreshShowInFolderAction();
    bool refreshGetLinkAction();

    Ui::TransferManagerDelegateWidget *mUi;
    QString mPauseResumeTransferDefaultIconName;
    // Unelided failure reason, so a resize never elides an already elided text
    QString mFailedReason;
    QPointer<TransferWidgetColumnsManager> mColumnManager;
    // Show in folder / Get link availability is looked up on the SDK, so it is
    // resolved once per transfer state and only for rows about to show their
    // buttons; the local file and the node are re-checked when the pointer
    // enters the row
    bool mQuickActionsResolved = false;
    // Whether the mouse was over this row on the last hover notification
    bool mIsHover = false;
    // file-search or file-question, depending on whether the local file still exists
    QString mShowInFolderIconName;
};

#endif // TRANSFERMANAGERDELEGATEWIDGET_H
