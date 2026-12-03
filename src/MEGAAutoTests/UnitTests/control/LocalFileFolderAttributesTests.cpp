#include "FileFolderAttributes.h"
#include <catch.hpp>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QTemporaryDir>
#include <QThreadPool>

#include <optional>

#ifdef Q_OS_WINDOWS
#include <QProcess>

#include <windows.h>
#endif

namespace
{
constexpr int RESULT_TIMEOUT_MS = 10000;

void writeFile(const QString& path, qint64 size)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    REQUIRE(file.write(QByteArray(static_cast<int>(size), 'x')) == size);
}

void setModifiedTime(const QString& path, const QDateTime& time)
{
    QFile file(path);
    REQUIRE(file.open(QIODevice::ReadWrite));
    REQUIRE(file.setFileTime(time, QFileDevice::FileModificationTime));
}

// Runs the event loop until the final (non placeholder) size arrives or the timeout expires.
std::optional<qint64> requestFinalSize(LocalFileFolderAttributes& attributes)
{
    QObject caller;
    std::optional<qint64> result;
    attributes.requestSize(&caller,
                           [&result](qint64 size)
                           {
                               if (size != FileFolderAttributes::NOT_READY)
                               {
                                   result = size;
                               }
                           });

    QDeadlineTimer deadline(RESULT_TIMEOUT_MS);
    while (!result && !deadline.hasExpired())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    return result;
}

std::optional<QDateTime> requestFinalModifiedTime(LocalFileFolderAttributes& attributes)
{
    QObject caller;
    std::optional<QDateTime> result;
    attributes.requestModifiedTime(&caller,
                                   [&result](const QDateTime& time)
                                   {
                                       if (time.isValid())
                                       {
                                           result = time;
                                       }
                                   });

    QDeadlineTimer deadline(RESULT_TIMEOUT_MS);
    while (!result && !deadline.hasExpired())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    return result;
}

void markHidden(const QString& path)
{
#ifdef Q_OS_WINDOWS
    const QString native = QDir::toNativeSeparators(path);
    const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
    REQUIRE(attributes != INVALID_FILE_ATTRIBUTES);
    REQUIRE(SetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()),
                               attributes | FILE_ATTRIBUTE_HIDDEN));
#else
    // Dot files are the hidden files on macOS and Linux; the caller already named it that way.
    REQUIRE(QFileInfo(path).fileName().startsWith(QLatin1Char('.')));
#endif
}
}

TEST_CASE("LocalFileFolderAttributes folder size")
{
    QTemporaryDir root;
    REQUIRE(root.isValid());

    SECTION("Sums every file in the tree, hidden files included")
    {
        writeFile(root.filePath(QLatin1String("a.bin")), 100);
        writeFile(root.filePath(QLatin1String("sub/b.bin")), 200);
        writeFile(root.filePath(QLatin1String("sub/deeper/c.bin")), 300);
        const QString hidden = root.filePath(QLatin1String("sub/.hidden.bin"));
        writeFile(hidden, 50);
        markHidden(hidden);

        LocalFileFolderAttributes attributes{QString()};
        attributes.setPath(root.path());

        const auto size = requestFinalSize(attributes);
        REQUIRE(size.has_value());
        CHECK(*size == 650);
    }

    SECTION("An empty folder has size 0")
    {
        LocalFileFolderAttributes attributes{QString()};
        attributes.setPath(root.path());

        const auto size = requestFinalSize(attributes);
        REQUIRE(size.has_value());
        CHECK(*size == 0);
    }

    SECTION("A missing folder is not readable")
    {
        LocalFileFolderAttributes attributes{QString()};
        attributes.setPath(root.filePath(QLatin1String("does-not-exist")));

        const auto size = requestFinalSize(attributes);
        REQUIRE(size.has_value());
        CHECK(*size == FileFolderAttributes::NOT_READABLE);
    }

    SECTION("Linked folders are not followed")
    {
        writeFile(root.filePath(QLatin1String("real/a.bin")), 100);
        writeFile(root.filePath(QLatin1String("outside/big.bin")), 5000);

#ifdef Q_OS_WINDOWS
        // A junction, as the user profile has (e.g. "Application Data"). Created with mklink so
        // the test needs no extra privileges.
        const QString junction =
            QDir::toNativeSeparators(root.filePath(QLatin1String("real/link")));
        const QString target = QDir::toNativeSeparators(root.filePath(QLatin1String("outside")));
        REQUIRE(QProcess::execute(QLatin1String("cmd.exe"),
                                  {QLatin1String("/c"),
                                   QLatin1String("mklink"),
                                   QLatin1String("/J"),
                                   junction,
                                   target}) == 0);
#else
        REQUIRE(QFile::link(root.filePath(QLatin1String("outside")),
                            root.filePath(QLatin1String("real/link"))));
#endif

        LocalFileFolderAttributes attributes{QString()};
        attributes.setPath(root.filePath(QLatin1String("real")));

        const auto size = requestFinalSize(attributes);
        REQUIRE(size.has_value());
        CHECK(*size == 100);
    }

#ifdef Q_OS_WINDOWS
    SECTION("A shortcut to an unreachable network share is counted, not resolved")
    {
        // QDirIterator resolves every .lnk and stats its target, which blocks for the SMB timeout
        // when the target share does not answer. 192.0.2.0/24 is TEST-NET-1 (RFC 5737) and is
        // never routed.
        //
        // The shortcut is a shell-generated link to \\192.0.2.1\share, stored as bytes because
        // creating it here is not possible: IShellLink::SetPath and SetIDList resolve the target
        // and block for the same timeout. IShellLink::GetPath(SLGP_UNCPRIORITY), which Qt uses to
        // read a .lnk, returns the UNC path for these bytes, so Qt would stat the target.
        static const char SHORTCUT_BASE64[] =
            "TAAAAAEUAgAAAAAAwAAAAAAAAEaAAgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
            "AAAAAQAAAAAAAAAAAAAAAAAAAOgAAAAMAACgFAAfWA0aLPAhvlBDiLBzZ/yW7zyzAAAArQC7r5M7"
            "nwAEAAAAAAAtAAAAMVNQU3ND5Qq+Q61PheRp3IYzmG4RAAAACwAAAAALAAAA//8AAAAAAABBAAAA"
            "MVNQUzDxJbfvRxoQpfECYIye66wlAAAACgAAAAAfAAAACgAAADEAOQAyAC4AMAAuADIALgAxAAAA"
            "AAAAAC0AAAAxU1BTOqS93rM3g0OR50SY2imVqxEAAAADAAAAABMAAAAAAAAAAAAAAAAAAAAAABcA"
            "wwAAXFwxOTIuMC4yLjFcc2hhcmUAAAAAAAAA";

        writeFile(root.filePath(QLatin1String("a.bin")), 100);

        const QByteArray shortcutBytes = QByteArray::fromBase64(QByteArray(SHORTCUT_BASE64));
        REQUIRE(shortcutBytes.size() == 312);
        QFile shortcut(root.filePath(QLatin1String("share.lnk")));
        REQUIRE(shortcut.open(QIODevice::WriteOnly));
        REQUIRE(shortcut.write(shortcutBytes) == shortcutBytes.size());
        shortcut.close();
        const qint64 shortcutSize = shortcutBytes.size();

        LocalFileFolderAttributes attributes{QString()};
        attributes.setPath(root.path());

        QElapsedTimer timer;
        timer.start();
        const auto size = requestFinalSize(attributes);
        REQUIRE(size.has_value());
        CHECK(*size == 100 + shortcutSize);
        CHECK(timer.elapsed() < 2000);

        // QTemporaryDir removes its tree through QDirIterator, which would resolve the shortcut
        // and block on the share. QFile::remove deletes the file without reading its metadata.
        REQUIRE(shortcut.remove());
    }
#endif
}

TEST_CASE("LocalFileFolderAttributes folder modified time")
{
    QTemporaryDir root;
    REQUIRE(root.isValid());

    const QDateTime older = QDateTime::currentDateTime().addDays(-10);
    const QDateTime newer = QDateTime::currentDateTime().addDays(-2);
    const QDateTime newest = QDateTime::currentDateTime().addDays(-1);

    const QString oldFile = root.filePath(QLatin1String("old.bin"));
    const QString newFile = root.filePath(QLatin1String("sub/new.bin"));
    const QString hiddenFile = root.filePath(QLatin1String("sub/.hidden.bin"));
    writeFile(oldFile, 10);
    writeFile(newFile, 10);
    writeFile(hiddenFile, 10);
    markHidden(hiddenFile);
    setModifiedTime(oldFile, older);
    setModifiedTime(newFile, newer);
    // Hidden files are left out of the folder's modified time, as before.
    setModifiedTime(hiddenFile, newest);

    LocalFileFolderAttributes attributes(root.path());

    const auto time = requestFinalModifiedTime(attributes);
    REQUIRE(time.has_value());
    CHECK(time->toSecsSinceEpoch() == newer.toSecsSinceEpoch());
}

TEST_CASE("LocalFileFolderAttributes destroyed while a size walk is running")
{
    // The walk runs on a QtConcurrent pool thread. Destroying the object must neither wait for it
    // nor let the job touch the destroyed object, and the caller must not get a late result.
    QTemporaryDir root;
    REQUIRE(root.isValid());
    for (int dir = 0; dir < 20; ++dir)
    {
        for (int file = 0; file < 200; ++file)
        {
            writeFile(root.filePath(QStringLiteral("d%1/f%2.bin").arg(dir).arg(file)), 1);
        }
    }

    QObject caller;
    bool finalResultReceived = false;

    auto* attributes = new LocalFileFolderAttributes(QString());
    attributes->setPath(root.path());
    attributes->requestSize(&caller,
                            [&finalResultReceived](qint64 size)
                            {
                                if (size != FileFolderAttributes::NOT_READY)
                                {
                                    finalResultReceived = true;
                                }
                            });
    delete attributes;

    REQUIRE(QThreadPool::globalInstance()->waitForDone(RESULT_TIMEOUT_MS));
    QCoreApplication::processEvents();

    CHECK_FALSE(finalResultReceived);
}
