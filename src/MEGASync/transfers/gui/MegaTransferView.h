#ifndef MEGATRANSFERVIEW_H
#define MEGATRANSFERVIEW_H

#include "TransferManagerLoadingItem.h"
#include "TransfersWidget.h"
#include "ViewLoadingScene.h"

#include <QFutureWatcher>
#include <QGraphicsEffect>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QTreeView>

class MegaTransferView : public LoadingSceneView<TransferManagerLoadingItem, QTreeView>
{
    Q_OBJECT

    struct SelectedIndexesInfo
    {
        QString titleText;
        QString actionText;
        bool isAnyCancellable;
        bool areAllCancellable;
        bool areAllSync;
        QMap<QMessageBox::StandardButton, QString> buttonsText;

        SelectedIndexesInfo():isAnyCancellable(false), areAllCancellable(true),areAllSync(true){}
    };

public:
    static const int CANCEL_MESSAGE_THRESHOLD;

    MegaTransferView(QWidget* parent = 0);
    void setup();
    void setup(TransfersWidget* tw);
    void enableContextMenu();

    void onPauseResumeVisibleRows(bool isPaused);
    void onCancelAllTransfers();
    void onClearAllTransfers();
    void onCancelAndClearVisibleTransfers();
    void onClearVisibleTransfers();

    int getVerticalScrollBarWidth() const;
    bool hasMultipleRowsSelected() const;

    SelectedIndexesInfo getVisibleCancelOrClearInfo();
    SelectedIndexesInfo getSelectedCancelOrClearInfo();

    //Static messages for messageboxes
    static QString cancelTransfersMultiSelectionTitleText();

    static QString clearTransfersMultiSelectionTitleText();

    static QString cancelAllDescriptionText();
    static QString cancelAndClearDescriptionText();
    static QString cancelCategoryTransfersDescriptionText();
    static QString cancelTransfersWithSyncDescriptionText();
    static QString cancelAndClearTransfersWithSyncDescriptionText();

    static QString clearAllCompletedTransfersWithSycnsDescriptionText();
    static QString clearAllCompletedDescriptionText();
    static QString clearCategoryTransfersDescriptionText();

    static QString cancelSelectedDescriptionText();
    static QString cancelAndClearSelectedDescriptionText();
    static QString cancelSelectedWithSyncsDescriptionText();

    static QString cancelAndClearSelectedWithSyncDescriptionText();
    static QString clearSelectedCompletedTransfersDescriptionText();

    static QString pauseActionText(qsizetype count);
    static QString resumeActionText(qsizetype count);
    static QString cancelActionText(qsizetype count);
    static QString clearActionText(qsizetype count);
    static QString cancelAndClearActionText(qsizetype count);

    static QString cancelSingleActionText();
    static QString clearSingleActionText();

    static QMap<QMessageBox::StandardButton, QString> getCancelDialogButtons();
    static QMap<QMessageBox::StandardButton, QString> getClearDialogButtons();

    static QString errorOpeningFileText();

public slots:
    void onPauseResumeSelection(bool pauseState);
    void onCancelVisibleTransfers();
    void onCancelSelectedTransfers();
    void onRetryVisibleTransfers();
    void onCancelClearSelection(bool isClear);

signals:
    void verticalScrollBarVisibilityChanged(bool status);
    void pauseResumeTransfersByContextMenu(bool pause);
    void allCancelled();

protected:
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    bool event(QEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void selectionChanged(const QItemSelection &selected, const QItemSelection &deselected) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private slots:
    void onCustomContextMenu(const QPoint& point);
    void moveToTopClicked();
    void moveUpClicked();
    void moveDownClicked();
    void moveToBottomClicked();
    void getLinkClicked();
    void openInMEGAClicked();
    void openItemClicked();
    void showInFolderClicked();
    void showInMegaClicked();
    void cancelSelectedClicked();
    void clearSelectedClicked();
    void pauseSelectedClicked();
    void resumeSelectedClicked();
    void onInternalMoveStarted();
    void onInternalMoveFinished();
    void onOpenUrlFinished();

private:
    QMenu *createContextMenu();
    void addSeparatorToContextMenu(bool& addSeparator, QMenu* contextMenu);

    void clearAllTransfers();
    void cancelAllTransfers();

    QModelIndexList getTransfers(bool onlyVisible, TransferData::TransferStates state = TransferData::TRANSFER_NONE);
    QModelIndexList getSelectedTransfers();

    void showOpeningFileError();

    friend class TransferManagerDelegateWidget;

    bool mDisableLink;
    bool mKeyNavigation;

    TransfersWidget* mParentTransferWidget;
    QFutureWatcher<bool> mOpenUrlWatcher;
};

#endif // MEGATRANSFERVIEW_H
