#ifndef MEGA_SYNC_PLUGIN_H
#define MEGA_SYNC_PLUGIN_H

#include "megasync-plugin-common.h"
#include <KAbstractFileItemActionPlugin>
#include <KActionMenu>
#include <KFileItemListProperties>

#include <QList>
#include <QString>

class MEGASyncPlugin: public KAbstractFileItemActionPlugin
{
    Q_OBJECT

public:
    explicit MEGASyncPlugin(QObject* parent = nullptr, const QVariantList& args = QVariantList());
    ~MEGASyncPlugin() override;
    QList<QAction*> actions(const KFileItemListProperties& fileItemInfos,
                            QWidget* parentWidget) override;

private Q_SLOTS:
    void getLinks();
    void uploadFiles();
    void viewOnMega();
    void viewPreviousVersions();
    void backupFolders();
    void syncFolder();

private:
    struct SelectedItem
    {
        QString path; // canonical path
        int state;
        bool isDir;
    };

    int getState(const QString& canonicalPath);
    QString getString(int type, int numFiles, int numFolders);
    QAction* createChildAction(KActionMenu* menu, int type, int numFiles = 0, int numFolders = 0);
    bool sendPathRequest(char type, const QString& canonicalPath);

    const QList<SelectedItem>& selection() const
    {
        return mSelection;
    }

    void endRequest();

    MegaExt::Client mClient;
    // Items selected when the menu was created, with their state at that time
    QList<SelectedItem> mSelection;
};

#endif
