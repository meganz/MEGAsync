#include "ScreenshotComponent.h"

#include "ScreenshotsController.h"

static bool qmlRegistrationDone = false;

ScreenshotComponent::ScreenshotComponent(QObject* parent):
    QMLComponent(parent)
{
    registerQmlModules();

    QmlManager::instance()->setRootContextProperty(QString::fromLatin1("screenshotComponentAccess"),
                                                   this);
}

void ScreenshotComponent::enableScreenshotUploads()
{
    ScreenshotsController::instance()->onEnableOfferAccepted();
}

QmlModuleType ScreenshotComponent::getQmlModuleType()
{
    return {QStringLiteral("screenshots"), QStringLiteral("Screenshot")};
}

void ScreenshotComponent::registerQmlModules()
{
    if (!qmlRegistrationDone)
    {
        qmlRegisterModule("ScreenshotComponent", 1, 0);

        qmlRegistrationDone = true;
    }
}
