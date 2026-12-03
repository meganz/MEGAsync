#include "StalledIssueBaseDelegateWidget.h"

#include "DialogOpener.h"
#include "MegaApplication.h"
#include "StalledIssueDelegate.h"
#include "StalledIssuesDialog.h"
#include "WordWrapLabel.h"

#include <QLayout>

StalledIssueBaseDelegateWidget::StalledIssueBaseDelegateWidget(QWidget *parent)
    : QWidget(parent),
      mDelegate(nullptr)
{
    connect(&mResizeNeedTimer, &QTimer::timeout, this, [this](){
        checkForSizeHintChanges();
    });
    mResizeNeedTimer.setInterval(50);
    mResizeNeedTimer.setSingleShot(true);
}

void StalledIssueBaseDelegateWidget::init()
{
    // By default the view widgets have transparent background
    QString styleS(styleSheet());
    styleS.prepend(QLatin1String("#%1\n{\nbackground-color: transparent;\n}\n").arg(objectName()));
    setStyleSheet(styleS);

    TokenParserWidgetManager::instance()->applyCurrentTheme(this);

    // Setting again its own parent will tell the widget that the stylesheet needs to be reloaded
    setParent(parentWidget(), windowFlags());

    // Refresh completely the widget
    show();
    TokenParserWidgetManager::instance()->polish(this);
    hide();
}

void StalledIssueBaseDelegateWidget::updateIndex()
{
    if(auto view = dynamic_cast<QWidget*>(parent()))
    {
        view->update();
    }
}

void StalledIssueBaseDelegateWidget::render(const QStyleOptionViewItem &,
            QPainter *painter,
            const QRegion &sourceRegion)
{
    QWidget::render(painter,QPoint(0,0),sourceRegion);
}

void StalledIssueBaseDelegateWidget::updateUi(const QModelIndex& index, const StalledIssueVariant & issueData)
{
    // Take the new index and data before telling the model, so anything the notification
    // triggers synchronously finds this widget consistent (case, index and data of one issue).
    const QModelIndex previousIndex(mCurrentIndex);
    if(mCurrentIndex != index)
    {
        mCurrentIndex = QPersistentModelIndex(index);
        mData = issueData;
    }

    MegaSyncApp->getStalledIssuesModel()->UiItemUpdate(previousIndex, index);

    refreshUi();
}

QModelIndex StalledIssueBaseDelegateWidget::getCurrentIndex() const
{
    return mCurrentIndex;
}

const StalledIssueVariant& StalledIssueBaseDelegateWidget::getData() const
{
    return mData;
}

void StalledIssueBaseDelegateWidget::reset()
{
    mData.reset();
    mCurrentIndex = QModelIndex();
}

QSize StalledIssueBaseDelegateWidget::sizeHint() const
{
    StalledIssue::Type sizeType = isHeader() ? StalledIssue::Header : StalledIssue::Body;

    QSize size;

    if(mData.getDelegateSize(sizeType).isValid())
    {
        size = mData.getDelegateSize(sizeType);
    }

    if(!size.isValid())
    {
        size = QWidget::sizeHint();

        // The inner WordWrapLabels report their height through heightForWidth(), which
        // QLayout::sizeHint() ignores (it sums the children's width-independent sizeHints).
        // Derive the height from the layout's height-for-width at our actual width so wrapped
        // (multi-line) labels make the row grow/shrink with the column width.
        if (layout() && layout()->hasHeightForWidth())
        {
            size.setHeight(layout()->totalHeightForWidth(width()));
        }

        mData.setDelegateSize(size, sizeType);
    }

    return size;
}

bool StalledIssueBaseDelegateWidget::isHeader() const
{
    return mCurrentIndex.isValid() && !mCurrentIndex.parent().isValid();
}

void StalledIssueBaseDelegateWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
}

bool StalledIssueBaseDelegateWidget::event(QEvent *event)
{
    if(event->type() == WordWrapLabel::HeightAdapted)
    {
        mResizeNeedTimer.start();
    }

    return QWidget::event(event);
}

void StalledIssueBaseDelegateWidget::checkForSizeHintChanges()
{
    if(mDelegate && mData.consultData())
    {
        layout()->activate();
        updateGeometry();

        mData.removeDelegateSize(StalledIssue::Header);
        mData.removeDelegateSize(StalledIssue::Body);

        //Update sizeHint cache
        sizeHint();

        if(auto stalledDelegate = dynamic_cast<StalledIssueDelegate*>(mDelegate))
        {
            stalledDelegate->updateSizeHint();
        }
    }
}

void StalledIssueBaseDelegateWidget::setDelegate(QStyledItemDelegate* newDelegate)
{
    mDelegate = newDelegate;
    if(auto stalledDelegate = dynamic_cast<StalledIssueDelegate*>(mDelegate))
    {
        connect(this,
            &StalledIssueBaseDelegateWidget::needsUpdate,
            stalledDelegate,
            &StalledIssueDelegate::updateView);
    }
}

void StalledIssueBaseDelegateWidget::updateSizeHint()
{
    mResizeNeedTimer.start();
}

bool StalledIssueBaseDelegateWidget::checkForExternalChanges(bool isSingleSelection)
{
    if (isSingleSelection &&
        MegaSyncApp->getStalledIssuesModel()->checkForExternalChanges(getCurrentIndex(), this))
    {
        updateSizeHint();
        return true;
    }

    return false;
}

bool StalledIssueBaseDelegateWidget::checkSelection(const QList<mega::MegaSyncStall::SyncStallReason>& reasons,
    SelectionInfo& info)
{
    auto dialog = DialogOpener::findDialog<StalledIssuesDialog>();
    info.selection = dialog->getDialog()->getSelection(reasons);

    if(checkForExternalChanges(info.selection.size() == 1))
    {
        return false;
    }

    info.msgInfo.parent = dialog ? dialog->getDialog() : nullptr;
    info.msgInfo.textFormat = Qt::RichText;
    info.msgInfo.buttons = QMessageBox::Ok | QMessageBox::Cancel;

    QMap<QMessageBox::Button, QString> textsByButton;
    //In order to keep the same context as before
    textsByButton.insert(QMessageBox::Cancel,
                         QCoreApplication::translate("LocalAndRemoteDifferentWidget", "Cancel"));
    textsByButton.insert(QMessageBox::Ok, QCoreApplication::translate("LocalAndRemoteDifferentWidget", "Apply"));

    info.similarSelection = MegaSyncApp->getStalledIssuesModel()->getIssuesByReason(reasons);
    if(info.similarSelection.size() != info.selection.size())
    {
        info.msgInfo.checkboxText =
            QCoreApplication::translate("LocalAndRemoteDifferentWidget", "Apply to all");
    }
    info.msgInfo.buttonsText = textsByButton;

    return true;
}
