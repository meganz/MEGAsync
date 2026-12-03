#ifndef TRANSFERBASEDELEGATEWIDGET
#define TRANSFERBASEDELEGATEWIDGET

#include "Preferences.h"
#include "TransferItem.h"

#include <QModelIndex>
#include <QSpacerItem>
#include <QStyleOptionViewItem>
#include <QToolButton>
#include <QWidget>

enum class TRANSFER_STATES
{
    STATE_COMPLETING = 0,
    STATE_RETRYING,
    STATE_STARTING,
    STATE_UPLOADING,
    STATE_DOWNLOADING,
    STATE_SYNCING,
    STATE_COMPLETED,
    STATE_PAUSED,
    STATE_FAILED,
    STATE_INQUEUE_PARENTHESIS,
    STATE_INQUEUE,
    STATE_RETRY,
    STATE_OUT_OF_TRANSFER_QUOTA,
    STATE_OUT_OF_STORAGE_SPACE
};

class TransferBaseDelegateWidget : public QWidget
{
    Q_OBJECT

public:
    enum class ActionHoverType
    {
        NONE = 0,
        HOVER_ENTER,
        HOVER_LEAVE
    };

    explicit TransferBaseDelegateWidget(QWidget* parent = nullptr);
    ~TransferBaseDelegateWidget(){}

    void updateUi(const QExplicitlySharedDataPointer<TransferData> transferData, int);

    virtual ActionHoverType mouseHoverTransfer(bool, const QPoint&)
    {
        return ActionHoverType::NONE;
    }

    // Applies the hover state (mouseHoverTransfer). Unless forced, nothing is done when it is
    // already the one applied for the transfer shown, in its current state. The widgets are
    // shared between the rows: use it instead of mouseHoverTransfer, so that a widget never
    // keeps the hover of another row or transfer.
    ActionHoverType setHover(bool isHover, const QPoint& pos, bool force = false);

    bool stateHasChanged();

    QExplicitlySharedDataPointer<TransferData> getData();

    QModelIndex getCurrentIndex() const;
    void setCurrentIndex(const QModelIndex &currentIndex);

    virtual void render(const QStyleOptionViewItem &, QPainter *painter, const QRegion &sourceRegion);

signals:
    void retryTransfer();

protected:
    bool setActionTransferIcon(QAbstractButton* button, const QString& iconName);
    // Small/thin/outline tokenizable icon painted with a color token, for actions that change
    // color on hover without a pre-exported themed variant
    bool setActionTransferIcon(QAbstractButton* button,
                               const QString& iconName,
                               const QString& colorToken);

    // Row action icons shared by both transfer lists, and the color tokens of their ghost
    // buttons at rest and under the mouse
    static const QString GET_LINK_ICON;
    static const QString SHOW_IN_FOLDER_ICON;
    static const QString MISSING_FILE_ICON;
    static const QString ACTION_TOKEN;
    static const QString ACTION_HOVER_TOKEN;

    bool isMouseHoverInAction(QAbstractButton* button, const QPoint& mousePos);
    void onRetryTransfer();

    bool isDataStillValid();

    virtual void updateTransferState() = 0;
    virtual void setFileNameAndType() = 0;
    virtual void setType() = 0;

    bool event(QEvent* event) override;

    QString getState(TRANSFER_STATES state);

    int getNameAvailableSize(QWidget* nameContainer, QWidget* syncLabel, QSpacerItem* spacer);
    QString getErrorText();

    virtual void reset();
    // To call when the hover state has been changed without setHover
    void invalidateHover();

private slots:
    void onTransferRemoved(const QModelIndex &parent, int first, int last);

private:
    Preferences* mPreferences;
    QExplicitlySharedDataPointer<TransferData> mData;
    QModelIndex mCurrentIndex;
    QHash<QWidget*, QString> mLastActionTransferIconName;
    TransferData::TransferState mPreviousState;
    // Hover state applied by setHover
    static constexpr int INVALID_HOVER_TAG = -1;
    int mHoverTag = INVALID_HOVER_TAG;
    TransferData::TransferState mHoverState = TransferData::TransferState::TRANSFER_NONE;
    bool mIsHoverApplied = false;
    QPoint mHoverPos;

    QString getErrorInContext();
};

#endif // TRANSFERBASEDELEGATEWIDGET
