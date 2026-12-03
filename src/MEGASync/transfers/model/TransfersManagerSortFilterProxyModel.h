#ifndef TRANSFERSSORTFILTERPROXYMODEL_H
#define TRANSFERSSORTFILTERPROXYMODEL_H

#include "TransferItem.h"
#include "TransfersSortFilterProxyBaseModel.h"

#include <QFutureWatcher>
#include <QMutex>
#include <QPointer>
#include <QReadWriteLock>
#include <QSortFilterProxyModel>

class TransferBaseDelegateWidget;
class TransfersModel;
class TransferWidgetColumnsManager;

class TransfersManagerSortFilterProxyModel : public TransfersSortFilterProxyBaseModel
{
        Q_OBJECT

public:
        TransfersManagerSortFilterProxyModel(QObject *parent = nullptr);
        ~TransfersManagerSortFilterProxyModel();

        void prepareForDeletion();

        void initProxyModel(SortCriterion sortCriterion, Qt::SortOrder order);

        bool moveRows(const QModelIndex& proxyParent, int proxyRow, int count,
                      const QModelIndex& destinationParent, int destinationChild) override;
        void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;
        int getSortCriterion() const;
        void setSourceModel(QAbstractItemModel *sourceModel) override;
        void setFilterFixedString(const QString &pattern);
        void refreshFilterFixedString();
        void textSearchTypeChanged();
        void setFilters(const TransferData::TransferTypes transferTypes,
                        const TransferData::TransferStates transferStates,
                        const Utilities::FileTypes fileTypes);
        void updateFilters();
        void resetAllFilters();
        unsigned long long getNumberOfItems(TransferData::TransferType transferType);

        TransferBaseDelegateWidget* createTransferManagerItem(QWidget *) override;

        qsizetype getPausedTransfers() const;
        bool areAllPaused() const;
        bool isAnyCancellable() const;
        qsizetype activeTransfers() const;
        bool areAllCancellable() const;
        bool areAllSync() const;
        bool isAnySync() const;
        bool areAllCompleted() const;
        bool isAnyCompleted() const;
        bool isAnyActive() const;
        bool isAnyFailed() const;
        bool areAllFailsPermanent() const;

        bool isEmpty() const;
        qsizetype transfersCount() const;

        bool isWorking() const override;

        bool isDragging() const;

        void setColumnManager(QPointer<TransferWidgetColumnsManager> newColumnManager);

        QModelIndexList mapToSourceList(const QModelIndexList& proxyIndexes);

    signals:
        void modelAboutToBeChanged();
        void modelChanged();
        void searchNumbersChanged();
        void pauseResumeTransfer(bool);
        void transferRetry();
        void transferCancelClear();

protected slots:
        void onCancelClearTransfer();
        void onPauseResumeTransfer();
        void onRetryTransfer();
        void onOpenTransfer();
        void onShowInFolderTransfer();
        void onGetLinkTransfer();

    protected:
        bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;
        bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
        QMimeData* mimeData(const QModelIndexList &indexes) const override;
        bool dropMimeData(const QMimeData* data, Qt::DropAction action, int destRow,
                                          int column, const QModelIndex& parent) override;

protected:
        TransferData::TransferStates mTransferStates;
        TransferData::TransferTypes mTransferTypes;
        Utilities::FileTypes mFileTypes;
        TransferData::TransferStates mNextTransferStates;
        TransferData::TransferTypes mNextTransferTypes;
        Utilities::FileTypes mNextFileTypes;
        SortCriterion mSortCriterion;
        Qt::SortOrder mSortOrder;

        mutable QSet<qsizetype> mDlNumber;
        mutable QSet<qsizetype> mUlNumber;
        mutable QSet<qsizetype> mNoSyncTransfers;
        mutable QSet<qsizetype> mActiveTransfers;
        mutable QSet<qsizetype> mPausedTransfers;
        mutable QSet<qsizetype> mCompletedTransfers;
        mutable QSet<qsizetype> mCompletingTransfers;
        mutable QSet<qsizetype> mFailedTransfers;
        mutable QSet<qsizetype> mPermanentFailedTransfers;

    private slots:
        void onRowsAboutToBeRemoved(const QModelIndex& parent, int first, int last);
        void onModelSortedFiltered();

private:
        ThreadPool* mThreadPool;
        QFutureWatcher<void> mFilterWatcher;
        // Set in the main thread from the start of a sort/filter job until its result has been
        // taken into account (onModelSortedFiltered)
        bool mIsWorking = false;
        bool mTearingDown = false;
        QString mFilterText;
        mutable QPointer<QMimeData> mInternalMoveMimeData;
        QPointer<TransferWidgetColumnsManager> mColumnManager;

        void removeActiveTransferFromCounter(TransferTag tag) const;
        void removePausedTransferFromCounter(TransferTag tag) const;
        void removeNonSyncedTransferFromCounter(TransferTag tag) const;
        void removeCompletedTransferFromCounter(TransferTag tag) const;
        void removeFailedTransferFromCounter(TransferTag tag) const;
        void removeCompletingTransferFromCounter(TransferTag tag) const;
        bool updateTransfersCounterFromTag(QExplicitlySharedDataPointer<TransferData> transfer) const;

        void startProcessingInOtherThread();
        void finishProcessingInOtherThread();
        void blockMutexesAndSignals(bool value);

        void invalidateModel();

        void resetAllCounters();
        void resetTransfersStateCounters();
};

#endif // TRANSFERSSORTFILTERPROXYMODEL_H
