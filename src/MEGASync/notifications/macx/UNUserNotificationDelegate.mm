#include "NotificationDelegate.h"
#include "Notificator.h"

@implementation UNUserNotificationDelegate

- (void)userNotificationCenter:(UNUserNotificationCenter *)center
  didReceiveNotificationResponse:(UNNotificationResponse *)response
  withCompletionHandler:(void (^)(void))completionHandler
{
    int64_t notificationKey = [response.notification.request.content.categoryIdentifier longLongValue];
    int64_t  activationType = [response.actionIdentifier integerValue];

    QHash<int64_t, DesktopAppNotification*>::iterator it
           = Notificator::notifications.find(notificationKey);
    if (it == Notificator::notifications.end())
    {
        return;
    }

    DesktopAppNotification* n = it.value();
    Notificator::notifications.erase(it);

    if (![response.actionIdentifier isEqualToString:UNNotificationDismissActionIdentifier])
    {
        emit n->activated((DesktopAppNotification::Action) activationType);
    }
    else
    {
        emit n->closed(DesktopAppNotification::CloseReason::Unknown);
    }

    completionHandler();
}


- (void)userNotificationCenter:(UNUserNotificationCenter *)center
       willPresentNotification:(UNNotification *)notification
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions options))completionHandler
{

    // Show the notification even when the app is in the foreground.
    completionHandler(UNNotificationPresentationOptionBanner |
                      UNNotificationPresentationOptionList   |
                      UNNotificationPresentationOptionSound);
}


@end
