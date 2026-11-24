#include "FileFolderAttributes.h"

#include "FullName.h"
#include "MegaApplication.h"
#include "RequestListenerManager.h"

#include <QEventLoop>
#include <sys/stat.h>
#include <sys/types.h>
#ifndef WIN32
#include <unistd.h>
#endif

#ifdef WIN32
#define stat _stat
#endif

#ifdef Q_OS_WINDOWS
#include <QTimeZone>

#include <windows.h>

namespace
{
// Walks a local tree with FindFirstFileExW only, and calls visit(size, lastWriteTime) for every
// regular file. Unlike QDirIterator it never resolves .lnk shortcuts (Qt reads each shortcut and
// stats its target, which can block for minutes when the target is an unreachable network share),
// never descends into reparse-point directories (junctions, directory symlinks, mount points) and
// skips file symlinks. The cancel flag is checked for every entry.
template<class Visitor>
void walkLocalTree(const QString& root,
                   bool includeHidden,
                   const std::atomic<bool>& cancelled,
                   Visitor&& visit)
{
    auto toLongPath = [](const QString& path) -> QString
    {
        if (path.startsWith(QLatin1String("\\\\?\\")))
        {
            return path;
        }
        if (path.startsWith(QLatin1String("\\\\")))
        {
            return QLatin1String("\\\\?\\UNC\\") + path.mid(2);
        }
        return QLatin1String("\\\\?\\") + path;
    };

    auto childPath = [](const QString& dir, const QString& name) -> QString
    {
        return dir.endsWith(QLatin1Char('\\')) ? dir + name : dir + QLatin1Char('\\') + name;
    };

    QStringList pendingDirs{QDir::toNativeSeparators(root)};
    while (!pendingDirs.isEmpty() && !cancelled)
    {
        const QString dir = pendingDirs.takeLast();
        const QString pattern = toLongPath(childPath(dir, QLatin1String("*")));

        WIN32_FIND_DATAW data;
        HANDLE findHandle = FindFirstFileExW(reinterpret_cast<LPCWSTR>(pattern.utf16()),
                                             FindExInfoBasic,
                                             &data,
                                             FindExSearchNameMatch,
                                             nullptr,
                                             FIND_FIRST_EX_LARGE_FETCH);
        if (findHandle == INVALID_HANDLE_VALUE)
        {
            continue;
        }

        do
        {
            if (cancelled)
            {
                break;
            }

            const QString name = QString::fromWCharArray(data.cFileName);
            if (name == QLatin1String(".") || name == QLatin1String(".."))
            {
                continue;
            }

            const DWORD attributes = data.dwFileAttributes;
            if (!includeHidden && (attributes & FILE_ATTRIBUTE_HIDDEN))
            {
                continue;
            }

            const bool isReparsePoint = attributes & FILE_ATTRIBUTE_REPARSE_POINT;
            if (attributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                if (!isReparsePoint)
                {
                    pendingDirs.append(childPath(dir, name));
                }
                continue;
            }

            // dwReserved0 holds the reparse tag when FILE_ATTRIBUTE_REPARSE_POINT is set. Other
            // reparse files (e.g. cloud placeholders) are counted with their logical size.
            if (isReparsePoint && data.dwReserved0 == IO_REPARSE_TAG_SYMLINK)
            {
                continue;
            }

            ULARGE_INTEGER size;
            size.LowPart = data.nFileSizeLow;
            size.HighPart = data.nFileSizeHigh;

            ULARGE_INTEGER writeTime;
            writeTime.LowPart = data.ftLastWriteTime.dwLowDateTime;
            writeTime.HighPart = data.ftLastWriteTime.dwHighDateTime;
            // FILETIME counts 100 ns intervals since 1601-01-01 UTC.
            constexpr qint64 EPOCH_DIFFERENCE_100NS = 116444736000000000LL;
            const qint64 msecsSinceEpoch =
                (static_cast<qint64>(writeTime.QuadPart) - EPOCH_DIFFERENCE_100NS) / 10000;

            visit(static_cast<qint64>(size.QuadPart),
                  QDateTime::fromMSecsSinceEpoch(msecsSinceEpoch, QTimeZone::UTC).toLocalTime());
        }
        while (FindNextFileW(findHandle, &data));

        FindClose(findHandle);
    }
}
}
#endif

FileFolderAttributes::FileFolderAttributes(QObject* parent):
    QObject(parent),
    mCancelled(std::make_shared<std::atomic<bool>>(false)),
    mValueIsConstant(false)
{
}

FileFolderAttributes::~FileFolderAttributes()
{
}

void FileFolderAttributes::initAllAttributes()
{
    preload(PRELOAD_BASIC);
}

void FileFolderAttributes::preload(int flags)
{
    Q_ASSERT(containsOnlyKnownFlags(flags));

    if (flags & PRELOAD_SIZE)
    {
        requestSize(nullptr, nullptr);
    }

    if (flags & PRELOAD_MODIFIED_TIME)
    {
        requestModifiedTime(nullptr, nullptr);
    }

    if (flags & PRELOAD_CREATED_TIME)
    {
        requestCreatedTime(nullptr, nullptr);
    }

    if (flags & PRELOAD_CRC)
    {
        requestCRC(nullptr, nullptr);
    }
}

void FileFolderAttributes::setValueUpdatesDisable()
{
    mValueIsConstant = true;
}

bool FileFolderAttributes::areValueUpdatesDisabled() const
{
    return mValueIsConstant;
}


void FileFolderAttributes::cancel()
{
    *mCancelled = true;
}

int64_t FileFolderAttributes::size() const
{
    return mValues.value(AttributeTypes::SIZE, -1).value<qint64>();
}

int64_t FileFolderAttributes::modifiedTimeInMSecs() const
{
    return mValues.value(AttributeTypes::MODIFIED_TIME).value<QDateTime>().toMSecsSinceEpoch();
}

QDateTime FileFolderAttributes::modifiedTime() const
{
    return mValues[AttributeTypes::MODIFIED_TIME].value<QDateTime>();
}

int64_t FileFolderAttributes::createdTimeInSecs() const
{
    return mValues.value(AttributeTypes::CREATED_TIME).value<QDateTime>().toSecsSinceEpoch();
}

QDateTime FileFolderAttributes::createdTime() const
{
    return mValues[AttributeTypes::CREATED_TIME].value<QDateTime>();
}

QString FileFolderAttributes::getCRC() const
{
    return mValues.value(AttributeTypes::CRC).toString();
}

bool FileFolderAttributes::attributeNeedsUpdate(QObject* caller, int type)
{
    //For attribute initialization
    if(!caller)
    {
        return true;
    }

    auto currentValue = mValues.value(type);
    auto currentTime = QDateTime::currentMSecsSinceEpoch();
    auto lastTimestamp = mRequestTimestamps.value(type, 0);
    if ((lastTimestamp == 0 ||
        (currentTime - lastTimestamp) > 2000) && (!currentValue.isValid() || !areValueUpdatesDisabled()))
    {
        mRequestTimestamps.insert(type, currentTime);
        return true;
    }

    return false;
}

void FileFolderAttributes::requestFinish(int type)
{
    auto contextObject = mRequests.take(type);
    if(contextObject)
    {
        contextObject->deleteLater();
    }
}

QObject *FileFolderAttributes::requestReady(int type, QObject *caller)
{
    if(caller && !mRequests.contains(type))
    {
        QObject* contextObject = new QObject(caller);
        mRequests.insert(type, contextObject);

        return contextObject;
    }

    return nullptr;
}


//LOCAL
LocalFileFolderAttributes::LocalFileFolderAttributes(const QString& path, QObject* parent):
    FileFolderAttributes(parent),
    mPath(path),
    mDirectoryIsEmpty(true)
{
    connect(&mModifiedTimeWatcher, &QFutureWatcher<QDateTime>::finished,
            this, &LocalFileFolderAttributes::onModifiedTimeCalculated);

    connect(&mFolderSizeFuture, &QFutureWatcher<qint64>::finished,
            this, &LocalFileFolderAttributes::onSizeCalculated);

    if (!mPath.isEmpty())
    {
        QDirIterator filesIt(mPath,
                             QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                             QDirIterator::Subdirectories);
        mDirectoryIsEmpty = !filesIt.hasNext();
    }
}

LocalFileFolderAttributes::~LocalFileFolderAttributes()
{
    // The folder walks run on a QtConcurrent pool thread with their own copy of the path and of
    // the cancel flag, so they never touch this object and may outlive it. Do not wait for them
    // here: this runs on the UI thread and a walk can block for a long time inside a single file
    // system call (e.g. on an unreachable network share). Signal cancellation and let the jobs
    // finish on their own; ~QFutureWatcher drops their results.
    cancel();

    disconnect(&mFolderSizeFuture, nullptr, this, nullptr);
    disconnect(&mModifiedTimeWatcher, nullptr, this, nullptr);
}

void LocalFileFolderAttributes::requestSize(QObject* caller, std::function<void(qint64)> func)
{
    if (requestValue<qint64>(caller, AttributeTypes::SIZE, func))
    {
        initValue<qint64>(AttributeTypes::SIZE, Status::NOT_READY);

        QFileInfo fileInfo(mPath);
        if (fileInfo.exists())
        {
            if (fileInfo.isFile())
            {
                mValues.insert(AttributeTypes::SIZE, fileInfo.size());
            }
            else
            {
                auto future = QtConcurrent::run(
                    [path = mPath, cancelled = mCancelled]() -> qint64
                    {
                        return calculateSize(path, cancelled);
                    });
                mFolderSizeFuture.setFuture(future);

                // We always send the size, even if the request is async...just to show on GUI a
                // "loading size..." or the most recent size while the new is received
                emit attributeReady(AttributeTypes::SIZE, true);
                return;
            }
        }
        else
        {
            mValues.insert(AttributeTypes::SIZE, static_cast<qint64>(Status::NOT_READABLE));
        }

        emit attributeReady(AttributeTypes::SIZE);
    }
}

void LocalFileFolderAttributes::requestModifiedTime(QObject* caller,std::function<void(const QDateTime&)> func)
{
    if (requestValue<QDateTime>(caller, AttributeTypes::MODIFIED_TIME, func))
    {
        QFileInfo fileInfo(mPath);

        if(fileInfo.exists())
        {
            if(fileInfo.isFile())
            {
                mValues.insert(AttributeTypes::MODIFIED_TIME, fileInfo.lastModified());
            }
            //Is local folder
            else
            {
                if (mDirectoryIsEmpty)
                {
                    requestCreatedTime(caller, func);
                }
                else
                {
                    auto future = QtConcurrent::run(
                        [path = mPath, cancelled = mCancelled]() -> QDateTime
                        {
                            return calculateModifiedTime(path, cancelled);
                        });
                    mModifiedTimeWatcher.setFuture(future);
                    //We always send the time, even if the request is async...just to show on GUI a "loading time..." or the most recent time while the new is received
                    emit attributeReady(AttributeTypes::MODIFIED_TIME, true);
                    return;
                }
            }
        }
        else
        {
            mValues.remove(AttributeTypes::MODIFIED_TIME);
        }
        emit attributeReady(AttributeTypes::MODIFIED_TIME);
    }
}

void LocalFileFolderAttributes::onModifiedTimeCalculated()
{
    auto newModifiedTime(mModifiedTimeWatcher.result());
    mValues.insert(AttributeTypes::MODIFIED_TIME, newModifiedTime);
    emit attributeReady(AttributeTypes::MODIFIED_TIME);
}

void LocalFileFolderAttributes::onSizeCalculated()
{
    mValues.insert(AttributeTypes::SIZE, mFolderSizeFuture.result());
    emit attributeReady(AttributeTypes::SIZE);
}

bool LocalFileFolderAttributes::attributeNeedsUpdate(QObject* caller, int type)
{
    if(mPath.isEmpty())
    {
        return false;
    }

    return FileFolderAttributes::attributeNeedsUpdate(caller, type);
}

void LocalFileFolderAttributes::requestCreatedTime(QObject* caller,std::function<void(const QDateTime&)> func)
{
    if (requestValue<QDateTime>(caller, AttributeTypes::CREATED_TIME, func))
    {
        QFileInfo fileInfo(mPath);
        if (fileInfo.exists())
        {
            QVariant& createdTime = mValues[AttributeTypes::CREATED_TIME];
#ifdef Q_OS_WINDOWS
            struct stat result;
            const QString sourcePath = mPath;
            QVarLengthArray<wchar_t, MAX_PATH + 1> file(sourcePath.length() + 2);
            sourcePath.toWCharArray(file.data());
            file[sourcePath.length()] = wchar_t{};
            file[sourcePath.length() + 1] = wchar_t{};
            if (_wstat(file.constData(), &result) == 0)
            {
                createdTime = QVariant::fromValue<QDateTime>(QDateTime::fromSecsSinceEpoch(result.st_ctime));
            }
#elif defined(Q_OS_MACOS)
            struct stat the_time;
            stat(mPath.toUtf8(), &the_time);
            createdTime = QVariant::fromValue<QDateTime>(
                QDateTime::fromSecsSinceEpoch(the_time.st_birthtimespec.tv_sec));
#elif defined(Q_OS_LINUX)
            createdTime = QVariant::fromValue<QDateTime>(QDateTime::fromSecsSinceEpoch(0));
#endif
            if (!fileInfo.isFile())
            {
                if (mDirectoryIsEmpty)
                {
                    mValues.insert(AttributeTypes::MODIFIED_TIME, mValues.value(AttributeTypes::CREATED_TIME));
                }
            }
        }

        emit attributeReady(AttributeTypes::CREATED_TIME);
    }
}

void LocalFileFolderAttributes::requestCRC(QObject *caller, std::function<void (const QString &)> func)
{
    if (requestValue<QString>(caller, AttributeTypes::CRC, func))
    {
        if (!mPath.isEmpty())
        {
            QFileInfo fileInfo(mPath);

            if (fileInfo.exists())
            {
                if (fileInfo.isFile())
                {
                    std::unique_ptr<char[]> crc(MegaSyncApp->getMegaApi()->getCRC(
                        QDir::toNativeSeparators(fileInfo.filePath()).toUtf8().constData()));
                    mValues.insert(AttributeTypes::CRC, QString::fromUtf8(crc.get()));
                }
            }
        }

        emit attributeReady(AttributeTypes::CRC);
    }
}

QDateTime LocalFileFolderAttributes::calculateModifiedTime(
    const QString& path,
    std::shared_ptr<const std::atomic<bool>> cancelled)
{
    QDateTime newDate;

#ifdef Q_OS_WINDOWS
    walkLocalTree(path,
                  false,
                  *cancelled,
                  [&newDate](qint64, const QDateTime& lastModified)
                  {
                      if (lastModified > newDate)
                      {
                          newDate = lastModified;
                      }
                  });
#else
    QDirIterator filesIt(path,
                         QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                         QDirIterator::Subdirectories);

    while (filesIt.hasNext())
    {
        if (*cancelled)
        {
            break;
        }

        filesIt.next();
        if(filesIt.fileInfo().lastModified() > newDate)
        {
            newDate = filesIt.fileInfo().lastModified();
        }
    }
#endif

    return newDate;
}

qint64 LocalFileFolderAttributes::calculateSize(const QString& path,
                                                std::shared_ptr<const std::atomic<bool>> cancelled)
{
    QFileInfo fileInfo(path);
    if (path.isEmpty() || !fileInfo.exists())
    {
        return NOT_READABLE;
    }

    if (fileInfo.isFile())
    {
        return fileInfo.isReadable() ? fileInfo.size() : static_cast<qint64>(NOT_READABLE);
    }

    qint64 newSize(0);

#ifdef Q_OS_WINDOWS
    walkLocalTree(path,
                  true,
                  *cancelled,
                  [&newSize](qint64 size, const QDateTime&)
                  {
                      newSize += size;
                  });
#else
    QDirIterator filesIt(path,
                         QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks | QDir::Hidden,
                         QDirIterator::Subdirectories);

    while (filesIt.hasNext())
    {
        if (*cancelled)
        {
            break;
        }

        filesIt.next();
        newSize += filesIt.fileInfo().size();
    }
#endif

    return newSize;
}

const QString& LocalFileFolderAttributes::getPath() const
{
    return mPath;
}

void LocalFileFolderAttributes::setPath(const QString &newPath)
{
    if(mPath != newPath)
    {
        mPath = newPath;
        mValues.clear();
    }
}

//REMOTE
RemoteFileFolderAttributes::RemoteFileFolderAttributes(const QString &filePath, QObject *parent, bool waitForAttributes)
    : FileFolderAttributes(parent),
      mFilePath(filePath),
      mHandle(mega::INVALID_HANDLE),
      mWaitForAttributes(waitForAttributes)

{
}

RemoteFileFolderAttributes::RemoteFileFolderAttributes(mega::MegaHandle handle, QObject* parent, bool waitForAttributes)
    : FileFolderAttributes(parent),
      mHandle(handle),
      mWaitForAttributes(waitForAttributes)
{
}

RemoteFileFolderAttributes::~RemoteFileFolderAttributes()
{
}

void RemoteFileFolderAttributes::initAllAttributes()
{
    preload(PRELOAD_ALL);
}

void RemoteFileFolderAttributes::preload(int flags)
{
    Q_ASSERT(containsOnlyKnownFlags(flags));

    FileFolderAttributes::preload(flags);

    if (flags & PRELOAD_USER)
    {
        requestUser(nullptr, nullptr);
    }

    if (flags & PRELOAD_VERSIONS)
    {
        requestVersions(nullptr, nullptr);
    }

    if (flags & PRELOAD_FILE_COUNT)
    {
        requestFileCount(nullptr, nullptr);
    }
}

void RemoteFileFolderAttributes::requestSize(QObject* caller,std::function<void(qint64)> func)
{
    if (requestValue<qint64>(caller, AttributeTypes::SIZE, func))
    {
        std::unique_ptr<mega::MegaNode> node = getNode();
        if(node)
        {
            if(node->isFile())
            {
                mValues.insert(AttributeTypes::SIZE, std::max(static_cast<long long>(node->getSize()), static_cast<long long>(0)));
            }
            else
            {
                auto listener = RequestListenerManager::instance().registerAndGetCustomFinishListener(
                    this,
                    [this](mega::MegaRequest* request, mega::MegaError* e) {
                        if (request->getType() == mega::MegaRequest::TYPE_FOLDER_INFO
                            && e->getErrorCode() == mega::MegaError::API_OK)
                        {
                            auto folderInfo = request->getMegaFolderInfo();
                            if (folderInfo)
                            {
                                mValues.insert(AttributeTypes::SIZE, std::max(folderInfo->getCurrentSize(), 0LL));
                            }
                        }

                        if (mEventLoop.isRunning())
                        {
                            mEventLoop.quit();
                        }
                        else
                        {
                            emit attributeReady(AttributeTypes::SIZE);
                        }
                    });

                MegaSyncApp->getMegaApi()->getFolderInfo(node.get(), listener.get());

                if (mWaitForAttributes && size() < 0 && !mEventLoop.isRunning())
                {
                    mEventLoop.exec();
                }
                else
                {
                    // We always send the size, even if the request is async...just to show on GUI a
                    // "loading size..." or the most recent size while the new is received
                    emit attributeReady(AttributeTypes::SIZE, true);
                    return;
                }
            }
        }

        emit attributeReady(AttributeTypes::SIZE);
    }
}

void RemoteFileFolderAttributes::requestFileCount(QObject *caller, std::function<void (int)> func)
{
    std::unique_ptr<mega::MegaNode> node = getNode();
    if(node && node->isFolder())
    {
        if (requestValue<int>(caller, RemoteAttributeTypes::FILE_COUNT, func))
        {
            initValue<int>(RemoteAttributeTypes::FILE_COUNT, Status::NOT_READY);

            auto listener = RequestListenerManager::instance().registerAndGetCustomFinishListener(
                this,
                [this](mega::MegaRequest* request, mega::MegaError* e) {
                    if (request->getType() == mega::MegaRequest::TYPE_FOLDER_INFO
                        && e->getErrorCode() == mega::MegaError::API_OK)
                    {
                        auto folderInfo = request->getMegaFolderInfo();
                        if(folderInfo)
                        {
                            mValues.insert(RemoteAttributeTypes::FILE_COUNT, std::max(folderInfo->getNumFiles(), 0));
                        }
                    }

                    if (mEventLoop.isRunning())
                    {
                        mEventLoop.quit();
                    }
                    else
                    {
                        emit attributeReady(RemoteAttributeTypes::FILE_COUNT);
                    }
                });

            MegaSyncApp->getMegaApi()->getFolderInfo(node.get(), listener.get());

            if(mWaitForAttributes && mValues.value(RemoteAttributeTypes::FILE_COUNT).toInt() < 0 && !mEventLoop.isRunning())
            {
                mEventLoop.exec();
            }
            else
            {
                //We always send the file count, even if the request is async...just to show on GUI a "loading file count..." or the most recent file count while the new is received
                emit attributeReady(RemoteAttributeTypes::FILE_COUNT, true);
                return;
            }
            emit attributeReady(RemoteAttributeTypes::FILE_COUNT);
        }
    }
}

void RemoteFileFolderAttributes::requestModifiedTime(QObject* caller,std::function<void(const QDateTime&)> func)
{
    if (requestValue<QDateTime>(caller, AttributeTypes::MODIFIED_TIME, func))
    {
        std::unique_ptr<mega::MegaNode> node = getNode();
        if(node)
        {
            int64_t newTime = node->isFile() ? node->getModificationTime()
                                     : node->getCreationTime();

            mValues.insert(AttributeTypes::MODIFIED_TIME, QDateTime::fromSecsSinceEpoch(newTime));
        }
        emit attributeReady(AttributeTypes::MODIFIED_TIME);
    }
}

void RemoteFileFolderAttributes::requestCreatedTime(QObject* caller,std::function<void(const QDateTime&)> func)
{
    if (requestValue<QDateTime>(caller, AttributeTypes::CREATED_TIME, func))
    {
        std::unique_ptr<mega::MegaNode> node = getNode(Version::First);
        if(node)
        {
            mValues.insert(AttributeTypes::CREATED_TIME, QDateTime::fromSecsSinceEpoch(node->getCreationTime()));
        }
        emit attributeReady(AttributeTypes::CREATED_TIME);
    }
}

void RemoteFileFolderAttributes::requestCRC(QObject *caller, std::function<void (const QString &)> func)
{
    if (requestValue<QString>(caller, AttributeTypes::CRC, func))
    {
        std::unique_ptr<mega::MegaNode> node = getNode();
        if (node)
        {
            if (const char* fp = node->getFingerprint())
            {
                std::unique_ptr<char[]> crc(MegaSyncApp->getMegaApi()->getCRCFromFingerprint(fp));
                mValues.insert(AttributeTypes::CRC, QString::fromUtf8(crc.get()));
            }
            else
            {
                mValues.remove(AttributeTypes::CRC);
            }
        }

        emit attributeReady(AttributeTypes::CRC);
    }
}

bool RemoteFileFolderAttributes::isCurrentUser() const
{
    return mIsCurrentUser;
}

void RemoteFileFolderAttributes::requestUser(QObject *caller, std::function<void (QString)> func)
{
    std::unique_ptr<mega::MegaNode> node = getNode();
    if (node)
    {
        if (requestValue<QString>(caller, RemoteAttributeTypes::USER, func))
        {
            if (node->getOwner() != MegaSyncApp->getMegaApi()->getMyUserHandleBinary())
            {
                mIsCurrentUser = false;
                mOwner = node->getOwner();
                mUserEmail.clear();
                mUserFullName = nullptr;
                mValues.remove(RemoteAttributeTypes::USER);

                auto listener =
                    RequestListenerManager::instance().registerAndGetCustomFinishListener(
                        this,
                        [this, caller](mega::MegaRequest* request, mega::MegaError* e)
                        {
                            if (e->getErrorCode() == mega::MegaError::API_OK)
                            {
                                auto emailFromRequest = request->getEmail();
                                if (emailFromRequest)
                                {
                                    mUserEmail = QString::fromUtf8(emailFromRequest);
                                    mUserFullName =
                                        UserAttributes::FullName::requestFullName(emailFromRequest);
                                }
                            }

                            if (mUserFullName)
                            {
                                if (mUserFullName->isAttributeReady())
                                {
                                    mValues.insert(RemoteAttributeTypes::USER,
                                                   mUserFullName->getFullName());
                                    emit attributeReady(RemoteAttributeTypes::USER);
                                }
                                else
                                {
                                    this->connect(
                                        mUserFullName.get(),
                                        &UserAttributes::FullName::fullNameReady,
                                        caller,
                                        [this](const QString& fullName)
                                        {
                                            mValues.insert(RemoteAttributeTypes::USER, fullName);
                                            emit attributeReady(RemoteAttributeTypes::USER);
                                        });
                                }
                            }
                            else
                            {
                                mValues.remove(RemoteAttributeTypes::USER);
                                emit attributeReady(RemoteAttributeTypes::USER);
                            }
                        });

                MegaSyncApp->getMegaApi()->getUserEmail(mOwner, listener.get());

                // We always send the user, even if the request is async...just to show on
                // GUI a "loading user..." or the most recent user while the new is received
                emit attributeReady(RemoteAttributeTypes::USER, true);
                return;
            }
            else
            {
                mIsCurrentUser = true;
                mOwner = mega::INVALID_HANDLE;
                mUserEmail.clear();
                mUserFullName = nullptr;
                mValues.remove(RemoteAttributeTypes::USER);
            }
            emit attributeReady(RemoteAttributeTypes::USER);
        }
    }
}

void RemoteFileFolderAttributes::requestVersions(QObject* caller, std::function<void (int)> func)
{
    if (requestValue<int>(caller, RemoteAttributeTypes::VERSIONS, func))
    {
        std::unique_ptr<mega::MegaNode> node = getNode();
        if (node)
        {
            std::unique_ptr<mega::MegaNodeList> nodeList(
                MegaSyncApp->getMegaApi()->getVersions(node.get()));

            mValues.insert(RemoteAttributeTypes::VERSIONS, nodeList->size());
        }

        emit attributeReady(RemoteAttributeTypes::VERSIONS);
    }
}

int RemoteFileFolderAttributes::versionCount()
{
    return mValues.value(RemoteAttributeTypes::VERSIONS, 0).toInt();
}

int RemoteFileFolderAttributes::fileCount()
{
    return mValues.value(RemoteAttributeTypes::FILE_COUNT, 0).toInt();
}

std::unique_ptr<mega::MegaNode> RemoteFileFolderAttributes::getNode(Version type) const
{
    std::unique_ptr<mega::MegaNode> node;
    std::unique_ptr<mega::MegaNode> lastVersionNode;

    if(mHandle != mega::INVALID_HANDLE)
    {
        node.reset(MegaSyncApp->getMegaApi()->getNodeByHandle(mHandle));
    }

    if(!node)
    {
        node.reset(MegaSyncApp->getMegaApi()->getNodeByPath(mFilePath.toUtf8().constData()));
    }

    if(node)
    {
        std::unique_ptr<mega::MegaNodeList> versions(MegaSyncApp->getMegaApi()->getVersions(node.get()));

        if(versions->size() > 1)
        {
            lastVersionNode.reset(versions->get(type == Version::Last ? 0 : (versions->size() - 1))->copy());
        }
        else
        {
            lastVersionNode = std::move(node);
        }
    }

    return lastVersionNode;
}

void RemoteFileFolderAttributes::setHandle(mega::MegaHandle newHandle)
{
    mHandle = newHandle;
}

bool RemoteFileFolderAttributes::attributeNeedsUpdate(QObject* caller, int type)
{
    if(mHandle == mega::INVALID_HANDLE)
    {
        return false;
    }

    return FileFolderAttributes::attributeNeedsUpdate(caller, type);

}
