#ifndef GUESTQMLDIALOG_H
#define GUESTQMLDIALOG_H

#include "QmlDialog.h"

class GuestQmlDialog : public QmlDialog
{
    Q_OBJECT

public:
    explicit GuestQmlDialog(QWindow* parent = nullptr);
    bool isHiddenForLongTime() const;

signals:
    void guestActiveChanged(bool active);
    void hideRequested();

public slots:
    void realocate();

protected:
    bool event(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void onActiveChanged();

    qint64 mLastHideTime = 0;
    bool mBlockedByModalWindow = false;
};

#endif // GUESTQMLDIALOG_H
