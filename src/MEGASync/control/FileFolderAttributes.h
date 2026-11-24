#ifndef FILEFOLDERATTRIBUTES_H
#define FILEFOLDERATTRIBUTES_H

#include "megaapi.h"

#include <QDateTime>
#include <QEventLoop>
#include <QFutureWatcher>

#include <atomic>
#include <functional>
#include <memory>

namespace UserAttributes{
class FullName;
}

class FileFolderAttributes : public QObject
{
    Q_OBJECT

protected:
    enum AttributeTypes
    {
        SIZE = 0,
        MODIFIED_TIME,
        CREATED_TIME,
        CRC,
        LOCAL_ATTRIBUTES = 10,
        REMOTE_ATTRIBUTES = 20,
        LAST
    };

public:
    enum Status
    {
        NOT_READY = -1,
        NOT_READABLE = -2
    };

    enum PreloadFlag
    {
        PRELOAD_NONE = 0x0,
        PRELOAD_SIZE = 0x1,
        PRELOAD_MODIFIED_TIME = 0x2,
        PRELOAD_CREATED_TIME = 0x4,
        PRELOAD_CRC = 0x8,
        PRELOAD_LAST = 0x10,
        PRELOAD_BASIC = PRELOAD_SIZE | PRELOAD_MODIFIED_TIME | PRELOAD_CREATED_TIME | PRELOAD_CRC
    };
    FileFolderAttributes(QObject* parent);
    virtual ~FileFolderAttributes();

    virtual void initAllAttributes();
    virtual void preload(int flags);
    void setValueUpdatesDisable();
    bool areValueUpdatesDisabled() const;

    virtual void requestSize(QObject*, std::function<void(qint64)>) = 0;
    virtual void requestModifiedTime(QObject*, std::function<void(const QDateTime&)>) = 0;
    virtual void requestCreatedTime(QObject*, std::function<void(const QDateTime&)>) = 0;
    virtual void requestCRC(QObject*, std::function<void(const QString&)>) = 0;

    void cancel();

    template <class Type>
    static std::shared_ptr<Type> convert(std::shared_ptr<FileFolderAttributes> attributes)
    {
        return std::dynamic_pointer_cast<Type>(attributes);
    }

    int64_t size() const;
    int64_t modifiedTimeInMSecs() const;
    QDateTime modifiedTime() const;
    int64_t createdTimeInSecs() const;
    QDateTime createdTime() const;
    QString getCRC() const;

signals:
    void attributeReady(int type, bool isPlaceHolder = false);
    void attributesChanged();

protected:
    virtual bool containsOnlyKnownFlags(int flags)
    {
        return (flags & ~PRELOAD_BASIC) == 0;
    }

    virtual bool attributeNeedsUpdate(QObject* caller, int type);
    QObject* requestReady(int type, QObject* caller);
    void requestFinish(int type);

    template <class ValueType>
    void initValue(int type, ValueType value)
    {
        if(!mValues.contains(type))
        {
            mValues.insert(type, value);
        }
    }

    template <class ValueType>
    bool requestValue(QObject* caller, int type, std::function<void(const ValueType&)> func)
    {
        if (attributeNeedsUpdate(caller, type))
        {
            if (auto context = requestReady(type, caller))
            {
                connect(this,
                    &FileFolderAttributes::attributeReady,
                    context,
                    [this, type, func](int signalType, bool isPlaceHolder) {
                        if (signalType == type && func)
                        {
                            auto value(mValues.value(type).value<ValueType>());
                            func(value);

                            if (!isPlaceHolder)
                            {
                                requestFinish(type);
                            }
                        }
                    });
            }
            return true;
        }
        else if (func)
        {
            // send the current value as we don´t need to update it (it was updated at most 2
            // seconds ago)
            func(mValues.value(type).value<ValueType>());
        }

        return false;
    }

    // Shared with the folder-walk jobs, which run on a QtConcurrent pool thread and may outlive
    // this object: cancel() sets it on the owner thread, the jobs read their own copy of the
    // pointer.
    std::shared_ptr<std::atomic<bool>> mCancelled;
    QMap<int, QPointer<QObject>> mRequests;
    QMap<int, int64_t> mRequestTimestamps;
    QMap<int, QVariant> mValues;
    bool mValueIsConstant;
};

class LocalFileFolderAttributes : public FileFolderAttributes
{
    Q_OBJECT

public:
    LocalFileFolderAttributes(const QString& path, QObject* parent = nullptr);
    ~LocalFileFolderAttributes() override;

    void requestSize(QObject* caller, std::function<void(qint64)> func) override;
    void requestModifiedTime(QObject* caller, std::function<void(const QDateTime&)> func) override;
    void requestCreatedTime(QObject* caller, std::function<void(const QDateTime&)> func) override;
    void requestCRC(QObject* caller, std::function<void(const QString&)> func) override;

    void setPath(const QString &newPath);
    const QString& getPath() const;

private slots:
    void onModifiedTimeCalculated();
    void onSizeCalculated();
    
private:
    bool attributeNeedsUpdate(QObject* caller, int type) override;

    // Run on a QtConcurrent pool thread. They only use their arguments, never this object, so a
    // job can safely outlive the LocalFileFolderAttributes that started it.
    static QDateTime calculateModifiedTime(const QString& path,
                                           std::shared_ptr<const std::atomic<bool>> cancelled);
    static qint64 calculateSize(const QString& path,
                                std::shared_ptr<const std::atomic<bool>> cancelled);

    QFutureWatcher<qint64> mFolderSizeFuture;
    QFutureWatcher<QDateTime> mModifiedTimeWatcher;
    QString mPath;
    bool mDirectoryIsEmpty;
};

class RemoteFileFolderAttributes : public FileFolderAttributes
{
    Q_OBJECT

public:
    RemoteFileFolderAttributes(const QString& filePath, QObject *parent, bool waitForAttributes);
    RemoteFileFolderAttributes(mega::MegaHandle handle, QObject *parent, bool waitForAttributes);

    ~RemoteFileFolderAttributes() override;

    enum RemotePreloadFlag
    {
        PRELOAD_NONE = 0x0,
        PRELOAD_USER = FileFolderAttributes::PRELOAD_LAST,
        PRELOAD_FILE_COUNT = PRELOAD_USER << 1,
        PRELOAD_VERSIONS = PRELOAD_FILE_COUNT << 1,
        PRELOAD_ALL = PRELOAD_USER | PRELOAD_FILE_COUNT | PRELOAD_VERSIONS |
                      FileFolderAttributes::PreloadFlag::PRELOAD_BASIC
    };

    void initAllAttributes() override;
    void preload(int flags) override;

    void requestSize(QObject* caller, std::function<void(qint64)> func) override;
    void requestFileCount(QObject* caller, std::function<void (int)> func);
    void requestModifiedTime(QObject* caller,std::function<void(const QDateTime&)> func) override;
    void requestCreatedTime(QObject* caller,std::function<void(const QDateTime&)> func) override;
    void requestCRC(QObject* caller,std::function<void(const QString&)> func) override;

    bool isCurrentUser() const;
    void requestUser(QObject* caller, std::function<void(QString)> func);
    void requestVersions(QObject*caller, std::function<void(int)> func);

    int versionCount();
    int fileCount();

    void setHandle(mega::MegaHandle newHandle);

protected:
    bool containsOnlyKnownFlags(int flags) override
    {
        return (flags & ~PRELOAD_ALL) == 0;
    }

private:
    bool attributeNeedsUpdate(QObject* caller, int type) override;

    enum class Version
    {
        First,
        Last
    };
    std::unique_ptr<mega::MegaNode> getNode(Version type = Version::Last) const;

    QString mFilePath;
    mega::MegaHandle mHandle;

    enum RemoteAttributeTypes
    {
        USER = AttributeTypes::REMOTE_ATTRIBUTES,
        FILE_COUNT,
        VERSIONS
    };

    QString mUserEmail;
    mega::MegaHandle mOwner = mega::INVALID_HANDLE;
    bool mIsCurrentUser = false;
    std::shared_ptr<const UserAttributes::FullName> mUserFullName;

    bool mWaitForAttributes;

    QEventLoop mEventLoop;
};

#endif // FILEFOLDERATTRIBUTES_H
