#include "AccountStateQuickWidget.h"

#include "AccountState.h"
#include "QmlModuleType.h"

#include <QQmlContext>

AccountStateQuickWidget::AccountStateQuickWidget(QWidget* parent):
    MegaQuickWidget(parent),
    mAccountState(new AccountState(this))
{
    rootContext()->setContextProperty(QString::fromLatin1("accountStateAccess"), mAccountState);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setSource(
        qmlModuleTypeUrl({QStringLiteral("settings"), QStringLiteral("AccountStateSurface")}));
}

AccountState* AccountStateQuickWidget::accountState() const
{
    return mAccountState;
}
