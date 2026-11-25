#include "Utilities.h"

// clang-format off
#include "Platform.h"
#include "gzjoin.h"
#include "MegaApiSynchronizedRequest.h"
#include "MegaApplication.h"
#include "MoveToMEGABin.h"
#include "Preferences.h"
#include "ServiceUrls.h"
#include "StatsEventHandler.h"
#include "EnumConverters.h"
#include "IconTokenizer.h"
#include "TokenParserWidgetManager.h"
// clang-format on

#include <QApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDirIterator>
#include <QFileInfo>
#include <QImageReader>
#include <QPixmapCache>
#include <QScopeGuard>
#include <QScreen>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextStream>

#include <cmath>
#include <iostream>

#ifndef WIN32
#include "megaapi.h"

#include <sys/stat.h>

#include <fcntl.h>
#include <unistd.h>
#include <utime.h>
#else
#include "WindowsFileAttributePath.h"

#include <shellapi.h>
#include <windows.h>
#endif

using namespace std;
using namespace mega;

namespace
{
constexpr char AVATARS_EXTENSION_FILTER[] = "*.jpg";
constexpr int MSEC_IN_1_SEC = 1000;
constexpr int HOURS_IN_1_DAY = 24;
constexpr int SECS_IN_1_MIN = 60;
constexpr int SECS_IN_1_HOUR = 3600;
constexpr int SECS_IN_1_DAY = 86400;
constexpr int SECS_IN_1_MONTH = 2592000;
constexpr int SECS_IN_1_YEAR = 31536000;
}

QHash<QString, QString> Utilities::extensionIcons;
QMap<Utilities::FolderType, QString> Utilities::folderIcons;
QHash<QString, Utilities::FileType> Utilities::fileTypes;
QHash<QString, QString> Utilities::languageNames;

std::unique_ptr<ThreadPool> ThreadPoolSingleton::instance = nullptr;

const long long KB = 1024;
const long long MB = 1024 * KB;
const long long GB = 1024 * MB;
const long long TB = 1024 * GB;

const long long DECIMAL_KB = 1000LL;
const long long DECIMAL_MB = 1000LL * DECIMAL_KB;
const long long DECIMAL_GB = 1000LL * DECIMAL_MB;
const long long DECIMAL_TB = 1000LL * DECIMAL_GB;

// Human-friendly list of forbidden chars for New Remote Folder
const QLatin1String Utilities::FORBIDDEN_CHARS("\\ / : \" * < > \? |");
// Forbidden chars PCRE using a capture list: [\\/:"\*<>?|]
const QRegularExpression Utilities::FORBIDDEN_CHARS_RX(QLatin1String("[\\\\/:\"*<>\?|]"));

const qint64 FILE_READ_BUFFER_SIZE = 8192;


void Utilities::initializeExtensions()
{
    // clang-format off
    // Chained QHash assignments are not safe in Qt6: inserting a key can rehash the table,
    // invalidating references held by outer assignments in the chain. Use individual assignments.
    extensionIcons[QString::fromLatin1("3ds")] = QString::fromLatin1("3D_%1");
    extensionIcons[QString::fromLatin1("3dm")] = QString::fromLatin1("3D_%1");
    extensionIcons[QString::fromLatin1("max")] = QString::fromLatin1("3D_%1");
    extensionIcons[QString::fromLatin1("obj")] = QString::fromLatin1("3D_%1");

    extensionIcons[QString::fromLatin1("aep")] = QString::fromLatin1("aftereffects_%1");
    extensionIcons[QString::fromLatin1("aet")] = QString::fromLatin1("aftereffects_%1");

    extensionIcons[QString::fromLatin1("mp3")]  = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("wav")]  = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("3ga")]  = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("aif")]  = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("aiff")] = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("flac")] = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("iff")]  = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("ogg")]  = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("m4a")]  = QString::fromLatin1("audio_%1");
    extensionIcons[QString::fromLatin1("wma")]  = QString::fromLatin1("audio_%1");

    extensionIcons[QString::fromLatin1("dxf")] = QString::fromLatin1("cad_%1");
    extensionIcons[QString::fromLatin1("dwg")] = QString::fromLatin1("cad_%1");

    extensionIcons[QString::fromLatin1("zip")]  = QString::fromLatin1("compressed_%1");
    extensionIcons[QString::fromLatin1("rar")]  = QString::fromLatin1("compressed_%1");
    extensionIcons[QString::fromLatin1("tgz")]  = QString::fromLatin1("compressed_%1");
    extensionIcons[QString::fromLatin1("gz")]   = QString::fromLatin1("compressed_%1");
    extensionIcons[QString::fromLatin1("bz2")]  = QString::fromLatin1("compressed_%1");
    extensionIcons[QString::fromLatin1("tbz")]  = QString::fromLatin1("compressed_%1");
    extensionIcons[QString::fromLatin1("tar")]  = QString::fromLatin1("compressed_%1");
    extensionIcons[QString::fromLatin1("7z")]   = QString::fromLatin1("compressed_%1");
    extensionIcons[QString::fromLatin1("sitx")] = QString::fromLatin1("compressed_%1");

    extensionIcons[QString::fromLatin1("sql")]   = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("accdb")] = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("db")]    = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("dbf")]   = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("mdb")]   = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("pdb")]   = QString::fromLatin1("web_lang_%1");

    extensionIcons[QString::fromLatin1("folder")] = QString::fromLatin1("folder_%1");

    extensionIcons[QString::fromLatin1("xls")]  = QString::fromLatin1("excel_%1");
    extensionIcons[QString::fromLatin1("xlsx")] = QString::fromLatin1("excel_%1");
    extensionIcons[QString::fromLatin1("xlt")]  = QString::fromLatin1("excel_%1");
    extensionIcons[QString::fromLatin1("xltm")] = QString::fromLatin1("excel_%1");

    extensionIcons[QString::fromLatin1("exe")]    = QString::fromLatin1("executable_%1");
    extensionIcons[QString::fromLatin1("com")]    = QString::fromLatin1("executable_%1");
    extensionIcons[QString::fromLatin1("bin")]    = QString::fromLatin1("executable_%1");
    extensionIcons[QString::fromLatin1("apk")]    = QString::fromLatin1("executable_%1");
    extensionIcons[QString::fromLatin1("app")]    = QString::fromLatin1("executable_%1");
    extensionIcons[QString::fromLatin1("msi")]    = QString::fromLatin1("executable_%1");
    extensionIcons[QString::fromLatin1("cmd")]    = QString::fromLatin1("executable_%1");
    extensionIcons[QString::fromLatin1("gadget")] = QString::fromLatin1("executable_%1");

    extensionIcons[QString::fromLatin1("fnt")] = QString::fromLatin1("font_%1");
    extensionIcons[QString::fromLatin1("otf")] = QString::fromLatin1("font_%1");
    extensionIcons[QString::fromLatin1("ttf")] = QString::fromLatin1("font_%1");
    extensionIcons[QString::fromLatin1("fon")] = QString::fromLatin1("font_%1");

    extensionIcons[QString::fromLatin1("gif")]  = QString::fromLatin1("image_%1");
    extensionIcons[QString::fromLatin1("tiff")] = QString::fromLatin1("image_%1");
    extensionIcons[QString::fromLatin1("bmp")]  = QString::fromLatin1("image_%1");
    extensionIcons[QString::fromLatin1("png")]  = QString::fromLatin1("image_%1");
    extensionIcons[QString::fromLatin1("tga")]  = QString::fromLatin1("image_%1");

    extensionIcons[QString::fromLatin1("ai")]  = QString::fromLatin1("illustrator_%1");
    extensionIcons[QString::fromLatin1("ait")] = QString::fromLatin1("illustrator_%1");

    extensionIcons[QString::fromLatin1("jpg")]  = QString::fromLatin1("image_%1");
    extensionIcons[QString::fromLatin1("jpeg")] = QString::fromLatin1("image_%1");
    extensionIcons[QString::fromLatin1("heic")] = QString::fromLatin1("image_%1");
    extensionIcons[QString::fromLatin1("webp")] = QString::fromLatin1("image_%1");

    extensionIcons[QString::fromLatin1("indd")] = QString::fromLatin1("indesign_%1");

    extensionIcons[QString::fromLatin1("jar")]   = QString::fromLatin1("web_data_%1");
    extensionIcons[QString::fromLatin1("java")]  = QString::fromLatin1("web_data_%1");
    extensionIcons[QString::fromLatin1("class")] = QString::fromLatin1("web_data_%1");

    extensionIcons[QString::fromLatin1("pdf")] = QString::fromLatin1("pdf_%1");

    extensionIcons[QString::fromLatin1("abr")] = QString::fromLatin1("photoshop_%1");
    extensionIcons[QString::fromLatin1("psb")] = QString::fromLatin1("photoshop_%1");
    extensionIcons[QString::fromLatin1("psd")] = QString::fromLatin1("photoshop_%1");

    extensionIcons[QString::fromLatin1("pps")]  = QString::fromLatin1("powerpoint_%1");
    extensionIcons[QString::fromLatin1("ppt")]  = QString::fromLatin1("powerpoint_%1");
    extensionIcons[QString::fromLatin1("pptx")] = QString::fromLatin1("powerpoint_%1");

    extensionIcons[QString::fromLatin1("prproj")] = QString::fromLatin1("premiere_%1");
    extensionIcons[QString::fromLatin1("ppj")]    = QString::fromLatin1("premiere_%1");

    extensionIcons[QString::fromLatin1("3fr")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("arw")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("bay")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("cr2")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("dcr")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("dng")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("fff")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("mef")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("mrw")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("nef")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("pef")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("rw2")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("srf")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("orf")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("rwl")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("ari")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("braw")] = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("crw")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("cr3")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("cap")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("dcs")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("drf")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("eip")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("erf")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("gpr")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("iiq")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("k25")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("kdc")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("mdc")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("mos")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("nrw")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("obm")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("ptx")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("pxn")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("r3d")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("raf")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("raw")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("rwz")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("sr2")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("srw")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("tif")]  = QString::fromLatin1("raw_%1");
    extensionIcons[QString::fromLatin1("x3f")]  = QString::fromLatin1("raw_%1");

    extensionIcons[QString::fromLatin1("ods")]    = QString::fromLatin1("spreadsheet_%1");
    extensionIcons[QString::fromLatin1("ots")]    = QString::fromLatin1("spreadsheet_%1");
    extensionIcons[QString::fromLatin1("gsheet")] = QString::fromLatin1("spreadsheet_%1");
    extensionIcons[QString::fromLatin1("nb")]     = QString::fromLatin1("spreadsheet_%1");
    extensionIcons[QString::fromLatin1("xlr")]    = QString::fromLatin1("spreadsheet_%1");

    extensionIcons[QString::fromLatin1("torrent")] = QString::fromLatin1("torrent_%1");
    extensionIcons[QString::fromLatin1("dmg")]     = QString::fromLatin1("dmg_%1");

    extensionIcons[QString::fromLatin1("txt")]   = QString::fromLatin1("text_%1");
    extensionIcons[QString::fromLatin1("rtf")]   = QString::fromLatin1("text_%1");
    extensionIcons[QString::fromLatin1("ans")]   = QString::fromLatin1("text_%1");
    extensionIcons[QString::fromLatin1("ascii")] = QString::fromLatin1("text_%1");
    extensionIcons[QString::fromLatin1("log")]   = QString::fromLatin1("text_%1");
    extensionIcons[QString::fromLatin1("wpd")]   = QString::fromLatin1("text_%1");

    extensionIcons[QString::fromLatin1("svgz")] = QString::fromLatin1("vector_%1");
    extensionIcons[QString::fromLatin1("svg")]  = QString::fromLatin1("vector_%1");
    extensionIcons[QString::fromLatin1("cdr")]  = QString::fromLatin1("vector_%1");
    extensionIcons[QString::fromLatin1("eps")]  = QString::fromLatin1("vector_%1");

    extensionIcons[QString::fromLatin1("mkv")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("webm")] = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("avi")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("mp4")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("m4v")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("mpg")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("mpeg")] = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("mov")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("3g2")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("3gp")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("asf")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("wmv")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("flv")]  = QString::fromLatin1("video_%1");
    extensionIcons[QString::fromLatin1("vob")]  = QString::fromLatin1("video_%1");

    extensionIcons[QString::fromLatin1("html")]  = QString::fromLatin1("web_data_%1");
    extensionIcons[QString::fromLatin1("xml")]   = QString::fromLatin1("web_data_%1");
    extensionIcons[QString::fromLatin1("shtml")] = QString::fromLatin1("web_data_%1");
    extensionIcons[QString::fromLatin1("dhtml")] = QString::fromLatin1("web_data_%1");
    extensionIcons[QString::fromLatin1("js")]    = QString::fromLatin1("web_data_%1");
    extensionIcons[QString::fromLatin1("css")]   = QString::fromLatin1("web_data_%1");

    extensionIcons[QString::fromLatin1("php")]   = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("php3")]  = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("php4")]  = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("php5")]  = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("phtml")] = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("inc")]   = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("asp")]   = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("pl")]    = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("cgi")]   = QString::fromLatin1("web_lang_%1");
    extensionIcons[QString::fromLatin1("py")]    = QString::fromLatin1("web_lang_%1");

    extensionIcons[QString::fromLatin1("doc")]  = QString::fromLatin1("word_%1");
    extensionIcons[QString::fromLatin1("docx")] = QString::fromLatin1("word_%1");
    extensionIcons[QString::fromLatin1("dotx")] = QString::fromLatin1("word_%1");
    extensionIcons[QString::fromLatin1("wps")]  = QString::fromLatin1("word_%1");

    extensionIcons[QString::fromLatin1("odt")] = QString::fromLatin1("openoffice_%1");
    extensionIcons[QString::fromLatin1("ods")] = QString::fromLatin1("openoffice_%1");
    extensionIcons[QString::fromLatin1("odp")] = QString::fromLatin1("openoffice_%1");
    extensionIcons[QString::fromLatin1("odb")] = QString::fromLatin1("openoffice_%1");
    extensionIcons[QString::fromLatin1("odg")] = QString::fromLatin1("openoffice_%1");

    extensionIcons[QString::fromLatin1("xd")]      = QString::fromLatin1("experiencedesign_%1");
    extensionIcons[QString::fromLatin1("pages")]   = QString::fromLatin1("pages_%1");
    extensionIcons[QString::fromLatin1("numbers")] = QString::fromLatin1("numbers_%1");
    extensionIcons[QString::fromLatin1("key")]     = QString::fromLatin1("keynote_%1");
    // clang-format on
}

void Utilities::initializeFileTypes()
{
    fileTypes[getExtensionPixmapName(QLatin1String("a.wav"), AttributeType::NONE)]
            = FileType::TYPE_AUDIO;
    fileTypes[getExtensionPixmapName(QLatin1String("a.mkv"), AttributeType::NONE)]
            = FileType::TYPE_VIDEO;
    fileTypes[getExtensionPixmapName(QLatin1String("a.tar"), AttributeType::NONE)]
            = FileType::TYPE_ARCHIVE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.torrent"), AttributeType::NONE)]
            = FileType::TYPE_ARCHIVE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.dmg"), AttributeType::NONE)]
            = FileType::TYPE_ARCHIVE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.xd"), AttributeType::NONE)]
            = FileType::TYPE_ARCHIVE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.sketch"), AttributeType::NONE)]
            = FileType::TYPE_ARCHIVE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.txt"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.odt"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.pdf"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.doc"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.ods"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.odt"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.ppt"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.pages"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.numbers"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.key"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.xml"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.xls"), AttributeType::NONE)]
            = FileType::TYPE_DOCUMENT;
    fileTypes[getExtensionPixmapName(QLatin1String("a.png"), AttributeType::NONE)]
            = FileType::TYPE_IMAGE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.jpg"), AttributeType::NONE)]
            = FileType::TYPE_IMAGE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.ai"), AttributeType::NONE)]
            = FileType::TYPE_IMAGE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.abr"), AttributeType::NONE)]
            = FileType::TYPE_IMAGE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.3fr"), AttributeType::NONE)]
            = FileType::TYPE_IMAGE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.svg"), AttributeType::NONE)]
            = FileType::TYPE_IMAGE;
    fileTypes[getExtensionPixmapName(QLatin1String("a.bin"), AttributeType::NONE)]
            = FileType::TYPE_OTHER;
    fileTypes[getExtensionPixmapName(QLatin1String("a.url"), AttributeType::NONE)] =
        FileType::TYPE_OTHER;
}

void Utilities::initializeFolderTypes()
{
    folderIcons[FolderType::TYPE_NORMAL] = QLatin1String("folder_%1");
    folderIcons[FolderType::TYPE_BACKUP_1] = QLatin1String("folder_backup_1_%1");
    folderIcons[FolderType::TYPE_BACKUP_2] = QLatin1String("folder_backup_2_%1");
    folderIcons[FolderType::TYPE_CAMERA_UPLOADS] = QLatin1String("folder_camera_uploads_%1");
    folderIcons[FolderType::TYPE_CHAT] = QLatin1String("folder_chat_%1");
    folderIcons[FolderType::TYPE_DROP] = QLatin1String("folder_drop_%1");
    folderIcons[FolderType::TYPE_INCOMING_SHARE] = QLatin1String("folder_incoming_%1");
    folderIcons[FolderType::TYPE_OUTGOING_SHARE] = QLatin1String("folder_outgoing_%1");
    folderIcons[FolderType::TYPE_REQUEST] = QLatin1String("folder_request_%1");
    folderIcons[FolderType::TYPE_SYNC] = QLatin1String("folder_sync_%1");
    folderIcons[FolderType::TYPE_USERS] = QLatin1String("folder_users_%1");
}

void Utilities::queueFunctionInAppThread(std::function<void()> fun) {
   QObject temporary;
   QObject::connect(&temporary, &QObject::destroyed, qApp, std::move(fun), Qt::QueuedConnection);
}

void Utilities::queueFunctionInObjectThread(QObject* object, std::function<void()> fun) {
   QObject temporary;
   QObject::connect(&temporary, &QObject::destroyed, object, std::move(fun), Qt::QueuedConnection);
}

void Utilities::getFolderSize(QString folderPath, long long *size)
{
    if (!folderPath.size())
    {
        return;
    }

    QDir dir(folderPath);
    QFileInfoList entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    for (int i = 0; i < entries.size(); i++)
    {
        QFileInfo info = entries[i];
        if (info.isFile())
        {
            (*size) += info.size();
        }
        else if (info.isDir())
        {
            getFolderSize(info.absoluteFilePath(), size);
        }
    }
}

qreal Utilities::getDevicePixelRatio()
{
    return qApp->devicePixelRatio();
}

QString Utilities::getPixmapName(const QString& iconName,
                                 AttributeTypes attribute,
                                 bool addResourcePrefix)
{
    QString name(iconName);
    if (addResourcePrefix)
    {
        name.prepend(QLatin1String(":"));
    }

    if (!attribute.testFlag(AttributeType::NONE))
    {
        FlagsConversions<AttributeTypes> convertEnum;
        QString stringAttr = convertEnum.getString(attribute).toLower();
        if (!stringAttr.isEmpty())
        {
            name.append(QLatin1String("_%1").arg(stringAttr));
        }
    }

    return name;
}

QString Utilities::getExtensionPixmapName(QString fileName, AttributeTypes attribute)
{
    QString icon;
    FlagsConversions<AttributeTypes> convertEnum;
    QString stringAttr = convertEnum.getString(attribute).toLower();

    if (extensionIcons.isEmpty())
    {
        initializeExtensions();
        initializeFileTypes();
    }

    QFileInfo f(fileName);
    if (extensionIcons.contains(f.suffix().toLower()))
    {
        icon = QString(extensionIcons[f.suffix().toLower()]).arg(stringAttr);
    }
    else
    {
        icon = QString::fromLatin1("generic_%1").arg(stringAttr);
    }

    return QLatin1String(":%1").arg(icon);
}

QString Utilities::getUndecryptedPixmapName(AttributeTypes attribute)
{
    FlagsConversions<AttributeTypes> convertEnum;
    QString stringAttr = convertEnum.getString(attribute).toLower();

    return QLatin1String(":%undecrypted_%1").arg(stringAttr);
}

QString Utilities::getFolderPixmapName(FolderType type, AttributeTypes attribute)
{
    FlagsConversions<AttributeTypes> convertEnum;
    QString stringAttr = convertEnum.getString(attribute).toLower();

    if (folderIcons.isEmpty())
    {
        initializeFolderTypes();
    }

    if (!folderIcons.contains(type))
    {
        type = FolderType::TYPE_NORMAL;
    }

    return QLatin1String(":%1").arg(folderIcons.value(type).arg(stringAttr));
}

Utilities::FileType Utilities::getFileType(QString fileName, AttributeTypes prefix)
{
    auto extensionPixmapName = getExtensionPixmapName(fileName, prefix);
    return fileTypes.value(extensionPixmapName,FileType::TYPE_OTHER);
}

QString Utilities::languageCodeToString(QString code)
{
    if (languageNames.isEmpty())
    {
        languageNames[QString::fromLatin1("ar")] = QString::fromUtf8("العربية"); // arabic
        languageNames[QString::fromLatin1("de")] = QString::fromUtf8("Deutsch");
        languageNames[QString::fromLatin1("en")] = QString::fromUtf8("English");
        languageNames[QString::fromLatin1("es")] = QString::fromUtf8("Español");
        languageNames[QString::fromLatin1("fr")] = QString::fromUtf8("Français");
        languageNames[QString::fromLatin1("id")] = QString::fromUtf8("Bahasa Indonesia");
        languageNames[QString::fromLatin1("it")] = QString::fromUtf8("Italiano");
        languageNames[QString::fromLatin1("ja")] = QString::fromUtf8("日本語"); // japanese
        languageNames[QString::fromLatin1("ko")] = QString::fromUtf8("한국어"); // korean
        languageNames[QString::fromLatin1("nl")] = QString::fromUtf8("Nederlands");
        languageNames[QString::fromLatin1("pl")] = QString::fromUtf8("Polski");
        languageNames[QString::fromLatin1("pt")] = QString::fromUtf8("Português");
        languageNames[QString::fromLatin1("ro")] = QString::fromUtf8("Română");
        languageNames[QString::fromLatin1("ru")] = QString::fromUtf8("Pусский");
        languageNames[QString::fromLatin1("th")] = QString::fromUtf8("ภาษาไทย"); // thai
        languageNames[QString::fromLatin1("tr")] = QString::fromUtf8("Türkçe");
        languageNames[QString::fromLatin1("vi")] = QString::fromUtf8("Tiếng Việt");
        languageNames[QString::fromLatin1("zh_CN")] = QString::fromUtf8("简体中文");
        languageNames[QString::fromLatin1("zh_TW")] = QString::fromUtf8("中文繁體");

        // Currently unsupported
        // languageNames[QString::fromLatin1("mi")] = QString::fromUtf8("Māori");
        // languageNames[QString::fromLatin1("ca")] = QString::fromUtf8("Català");
        // languageNames[QString::fromLatin1("eu")] = QString::fromUtf8("Euskara");
        // languageNames[QString::fromLatin1("af")] = QString::fromUtf8("Afrikaans");
        // languageNames[QString::fromLatin1("no")] = QString::fromUtf8("Norsk");
        // languageNames[QString::fromLatin1("bs")] = QString::fromUtf8("Bosanski");
        // languageNames[QString::fromLatin1("da")] = QString::fromUtf8("Dansk");
        // languageNames[QString::fromLatin1("el")] = QString::fromUtf8("ελληνικά");
        // languageNames[QString::fromLatin1("lt")] = QString::fromUtf8("Lietuvos");
        // languageNames[QString::fromLatin1("lv")] = QString::fromUtf8("Latviešu");
        // languageNames[QString::fromLatin1("mk")] = QString::fromUtf8("македонски");
        // languageNames[QString::fromLatin1("hi")] = QString::fromUtf8("हिंदी");
        // languageNames[QString::fromLatin1("ms")] = QString::fromUtf8("Bahasa Malaysia");
        // languageNames[QString::fromLatin1("cy")] = QString::fromUtf8("Cymraeg");
        // languageNames[QString::fromLatin1("ee")] = QString::fromUtf8("Eesti");
        // languageNames[QString::fromLatin1("fa")] = QString::fromUtf8("فارسی");
        // languageNames[QString::fromLatin1("hr")] = QString::fromUtf8("Hrvatski");
        // languageNames[QString::fromLatin1("ka")] = QString::fromUtf8("ქართული");
        // languageNames[QString::fromLatin1("cs")] = QString::fromUtf8("Čeština");
        // languageNames[QString::fromLatin1("sk")] = QString::fromUtf8("Slovenský");
        // languageNames[QString::fromLatin1("sl")] = QString::fromUtf8("Slovenščina");
        // languageNames[QString::fromLatin1("hu")] = QString::fromUtf8("Magyar");
        // languageNames[QString::fromLatin1("fi")] = QString::fromUtf8("Suomi");
        // languageNames[QString::fromLatin1("sr")] = QString::fromUtf8("српски");
        // languageNames[QString::fromLatin1("sv")] = QString::fromUtf8("Svenska");
        // languageNames[QString::fromLatin1("bg")] = QString::fromUtf8("български");
        // languageNames[QString::fromLatin1("he")] = QString::fromUtf8("עברית");
        // languageNames[QString::fromLatin1("tl")] = QString::fromUtf8("Tagalog");
        // languageNames[QString::fromLatin1("uk")] = QString::fromUtf8("Українська");
        // languageNames[QString::fromLatin1("pt")] = QString::fromUtf8("Português");
    }
    return languageNames.value(code);
}

struct IconCache
{
    std::map<QString, QIcon> mIcons;

    QIcon& getDirect(QString resourceName)
    {
        auto i = mIcons.find(resourceName);
        if (i == mIcons.end())
        {
            auto pair = mIcons.emplace(resourceName, QIcon());
            i = pair.first;
            i->second.addFile(resourceName, QSize(), QIcon::Normal, QIcon::Off);
            i->second.addFile(resourceName, QSize(), QIcon::Selected, QIcon::Off);
        }
        return i->second;
    }

    QIcon& getByExtension(const QString& fileName, const Utilities::AttributeType& attribute)
    {
        return getDirect(Utilities::getExtensionPixmapName(fileName, attribute));
    }

    void clear()
    {
        mIcons.clear();
    }
};

IconCache gIconCache;

double Utilities::toDoubleInUnit(unsigned long long bytes, unsigned long long unit)
{
    double decimalMultiplier = 100.0;
    double multipliedValue = decimalMultiplier * static_cast<double>(bytes);
    return static_cast<int>(round(multipliedValue / static_cast<double>(unit))) / decimalMultiplier;
}

QString Utilities::getTimeFormat(const TimeInterval &interval)
{
    QString timeFormat;

    if (interval.days)
    {
        timeFormat = QCoreApplication::translate("Utilities", "[DAYS] [HOURS]");
        if (!interval.hours)
        {
            timeFormat.remove(QString::fromLatin1("[HOURS]"));
        }
    }
    else if (interval.hours)
    {
        timeFormat = QCoreApplication::translate("Utilities", "[HOURS] [MINUTES]");
        if (!interval.minutes)
        {
            timeFormat.remove(QString::fromLatin1("[MINUTES]"));
        }
    }
    else
    {
        timeFormat = QCoreApplication::translate("Utilities", "[MINUTES] [SECONDS]");
        if (!interval.minutes)
        {
            timeFormat.remove(QString::fromLatin1("[MINUTES]"));
        }
        if (!interval.useSecondPrecision)
        {
            timeFormat.remove(QString::fromLatin1("[SECONDS]"));
        }
    }

    return timeFormat.trimmed();
}

QString Utilities::filledTimeString(const QString& timeFormat, const TimeInterval& interval)
{
    static const QString DAYS = QString::fromLatin1("[DAYS]");
    static const QString HOURS = QString::fromLatin1("[HOURS]");
    static const QString MINUTES = QString::fromLatin1("[MINUTES]");
    static const QString SECONDS = QString::fromLatin1("[SECONDS]");

    QString daysFormat = QCoreApplication::translate("Utilities", "%1d");
    QString hoursFormat = QCoreApplication::translate("Utilities", "%1h");
    QString minutesFormat = QCoreApplication::translate("Utilities", "%1m");
    QString secondsFormat = QCoreApplication::translate("Utilities", "%1s");
    QString onlySecondsFormat = QCoreApplication::translate("Utilities", "%1 sec");

    QString timeString = timeFormat;
    QString timeCountStr;

    if (timeString.contains(DAYS))
    {
        timeCountStr = daysFormat.arg(interval.days, 2, 10, QLatin1Char('0'));
        timeString.replace(DAYS, timeCountStr);
    }

    if (timeString.contains(HOURS))
    {
        timeCountStr = hoursFormat.arg(interval.hours, 2, 10, QLatin1Char('0'));
        timeString.replace(HOURS, timeCountStr);
    }

    if (timeString.contains(MINUTES))
    {
        timeCountStr = minutesFormat.arg(interval.minutes, 2, 10, QLatin1Char('0'));
        timeString.replace(MINUTES, timeCountStr);
    }

    if (timeString.contains(SECONDS))
    {
        // No other field than seconds
        if (timeString == timeFormat)
        {
            timeCountStr = onlySecondsFormat.arg(interval.seconds, 2, 10, QLatin1Char('0'));
            timeString.replace(SECONDS, timeCountStr);
        }
        else
        {
            timeCountStr = secondsFormat.arg(interval.seconds, 2, 10, QLatin1Char('0'));
            timeString.replace(SECONDS, timeCountStr);
        }
    }

    return cleanedTimeString(timeString);
}

QString Utilities::cleanedTimeString(const QString &timeString)
{
    QString cleanedStr = timeString;
    if(!cleanedStr.isEmpty() && cleanedStr.at(0) == QLatin1Char('0'))
    {
        cleanedStr.replace(0, 1, QLatin1Char(' '));
    }
    return cleanedStr;
}

long long Utilities::getNearestUnit(long long bytes)
{
    if (bytes >= TB)
    {
        return TB;
    }
    else if (bytes >= GB)
    {
        return GB;
    }
    else if (bytes >= MB)
    {
        return MB;
    }
    else if (bytes >= KB)
    {
        return KB;
    }
    return 1;
}

QIcon Utilities::getCachedPixmap(QString fileName)
{
    return gIconCache.getDirect(fileName);
}

QIcon Utilities::getIcon(const QString& iconName, AttributeTypes attribute)
{
    return gIconCache.getDirect(getPixmapName(iconName, attribute));
}

QPixmap Utilities::getColoredPixmap(const QString& iconName,
                                    AttributeTypes attributes,
                                    const QString& token,
                                    const QSize& size,
                                    qreal devicePixelRatio)
{
    auto pixmap(Utilities::getPixmap(iconName, attributes, size, devicePixelRatio));
    auto coloredPixmap =
        IconTokenizer::changePixmapColor(pixmap,
                                         TokenParserWidgetManager::instance()->getColor(token));
    return coloredPixmap.value_or(pixmap);
}

QPixmap Utilities::getPixmap(const QString& iconName,
                             AttributeTypes attribute,
                             const QSize& size,
                             qreal devicePixelRatio)
{
    if (size.isEmpty())
    {
        qWarning() << __func__ << " Error size argument is nullptr";

        return QPixmap();
    }

    return getIcon(iconName, attribute).pixmap(size, devicePixelRatio);
}

QIcon Utilities::getExtensionPixmap(QString fileName, AttributeTypes attribute)
{
    return gIconCache.getDirect(getExtensionPixmapName(fileName, attribute));
}

QIcon Utilities::getFolderPixmap(FolderType type, AttributeTypes attribute)
{
    return gIconCache.getDirect(getFolderPixmapName(type, attribute));
}

void Utilities::clearIconCache()
{
    QPixmapCache::clear();
    gIconCache.clear();
}

QString Utilities::getAvatarPath(QString email)
{
    if (!email.size())
    {
        return QString();
    }

    QString avatarsPath =
        QString::fromUtf8("%1/avatars/%2.jpg").arg(Preferences::instance()->getDataPath(), email);
    return QDir::toNativeSeparators(avatarsPath);
}

void Utilities::removeAvatars()
{
    const QString avatarsPath = QString::fromUtf8("%1/avatars/").arg(Preferences::instance()->getDataPath());
    QDir avatarsDirectory(avatarsPath);
    avatarsDirectory.setNameFilters(QStringList() << QString::fromUtf8(::AVATARS_EXTENSION_FILTER));
    avatarsDirectory.setFilter(QDir::Files);
    const QStringList avatars = avatarsDirectory.entryList();
    for(const QString &avatar: avatars)
    {
        avatarsDirectory.remove(avatar);
    }
}

bool Utilities::removeRecursively(QString path)
{
    if (!path.size())
    {
        return false;
    }

    QDir dir(path);
    bool success = false;
    QString qpath = QDir::toNativeSeparators(dir.absolutePath());
    MegaApi::removeRecursively(qpath.toUtf8().constData());
    success = dir.rmdir(dir.absolutePath());
    return success;
}

// Renders the owner/group/other bits of `permissions` as a POSIX style octal mode. Only
// used to make the messages below actionable; the platform layer owns the bits themselves
// (see AbstractPlatform::restrictToOwner).
static QString toOctalMode(QFile::Permissions permissions)
{
    const auto digit =
        [permissions](QFile::Permission read, QFile::Permission write, QFile::Permission execute)
    {
        return ((permissions & read) ? 4 : 0) + ((permissions & write) ? 2 : 0) +
               ((permissions & execute) ? 1 : 0);
    };

    return QString::fromLatin1("0%1%2%3")
        .arg(digit(QFile::ReadOwner, QFile::WriteOwner, QFile::ExeOwner))
        .arg(digit(QFile::ReadGroup, QFile::WriteGroup, QFile::ExeGroup))
        .arg(digit(QFile::ReadOther, QFile::WriteOther, QFile::ExeOther));
}

void Utilities::restrictFolderToOwner(const QString& folder, const PermissionsLogger& logger)
{
    // Nothing to protect if the folder is not there. Worth reporting on its own: the
    // caller expects to have created it, so whatever is written into it next fails too.
    if (!QFileInfo(folder).isDir())
    {
        logger(MegaApi::LOG_LEVEL_ERROR,
               QString::fromUtf8("Folder is missing, its access cannot be restricted to the "
                                 "owner: %1")
                   .arg(folder));
        return;
    }

    auto platform = Platform::getInstance();
    if (platform->isRestrictedToOwner(folder))
    {
        return;
    }

    const QString previousMode = toOctalMode(QFile::permissions(folder));

    if (!platform->restrictToOwner(folder))
    {
        logger(MegaApi::LOG_LEVEL_ERROR,
               QString::fromUtf8("Failed to restrict the folder access to the owner, it stays "
                                 "accessible to other users (mode %1): %2")
                   .arg(previousMode, folder));
        return;
    }

    // Confirm the change actually took effect: some filesystems (FAT/exFAT, some network
    // mounts) accept the request and keep their own fixed, permissive permissions, so a
    // reported success is not enough to consider the content protected.
    if (!platform->isRestrictedToOwner(folder))
    {
        logger(MegaApi::LOG_LEVEL_ERROR,
               QString::fromUtf8("Folder is still accessible to other users after restricting "
                                 "its access (mode %1, was %2), the filesystem may not support "
                                 "permissions: %3")
                   .arg(toOctalMode(QFile::permissions(folder)), previousMode, folder));
        return;
    }

    logger(MegaApi::LOG_LEVEL_INFO,
           QString::fromUtf8("Folder was accessible to other users (mode %1), access restricted "
                             "to the owner only: %2")
               .arg(previousMode, folder));
}

void Utilities::copyRecursively(QString srcPath, QString dstPath)
{
    if (!srcPath.size() || !dstPath.size())
    {
        return;
    }

    QFileInfo source(srcPath);
    if (!source.exists())
    {
        return;
    }

    if (srcPath == dstPath)
    {
        return;
    }

    QFile dst(dstPath);
    if (dst.exists())
    {
        return;
    }

    if (source.isFile())
    {
        QFile src(srcPath);
        src.copy(dstPath);
#ifndef _WIN32
       QFileInfo info(src);
       time_t t = info.lastModified().toSecsSinceEpoch();
       struct utimbuf times = { t, t };
       utime(dstPath.toUtf8().constData(), &times);
#endif
    }
    else if (source.isDir())
    {
        QDir dstDir(dstPath);
        dstDir.mkpath(QString::fromLatin1("."));
        QDirIterator di(srcPath, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        while (di.hasNext())
        {
            di.next();
            if (!di.fileInfo().isSymLink())
            {
                copyRecursively(di.filePath(), dstPath + QDir::separator() + di.fileName());
            }
        }
    }
}

QString Utilities::getTimeString(long long secs, bool secondPrecision)
{
    TimeInterval interval(secs, secondPrecision);
    return filledTimeString(getTimeFormat(interval), interval);
}

QString Utilities::getAddedTimeString(long long secs)
{
    if (secs < 2)
    {
        return QCoreApplication::translate("Utilities", "Added just now");
    }
    else if (secs < SECS_IN_1_MIN)
    {
        const int secsAsInt = static_cast<int>(secs);
        return QCoreApplication::translate("Utilities", "Added %n second ago", "", secsAsInt);
    }
    else if (secs < SECS_IN_1_HOUR)
    {
        const int minutes = static_cast<int>(secs/SECS_IN_1_MIN);
        return QCoreApplication::translate("Utilities", "Added %n minute ago", "", minutes);
    }
    else if (secs < SECS_IN_1_DAY)
    {
        const int hours = static_cast<int>(secs/SECS_IN_1_HOUR);
        return QCoreApplication::translate("Utilities", "Added %n hour ago", "", hours);
    }
    else if (secs < SECS_IN_1_MONTH)
    {
        const int days = static_cast<int>(secs/SECS_IN_1_DAY);
        return QCoreApplication::translate("Utilities", "Added %n day ago", "", days);
    }
    else if (secs < SECS_IN_1_YEAR)
    {
        const int months = static_cast<int>(secs/SECS_IN_1_MONTH);
        return QCoreApplication::translate("Utilities", "Added %n month ago", "", months);
    }
    // We might not need century precision... give years.
    else
    {
        const int years = static_cast<int>(secs/SECS_IN_1_YEAR);
        return QCoreApplication::translate("Utilities", "Added %n year ago", "", years);
    }
}

QString Utilities::getSizeString(long long bytes)
{
    QString language = ((MegaApplication*)qApp)->getCurrentLanguageCode();
    QLocale locale(language);

    if (bytes >= TB)
    {
        return locale.toString(toDoubleInUnit(bytes, TB)) + QString::fromLatin1(" ")
                + QCoreApplication::translate("Utilities", "TB");
    }

    if (bytes >= GB)
    {
        return locale.toString(toDoubleInUnit(bytes, GB)) + QString::fromLatin1(" ")
                + QCoreApplication::translate("Utilities", "GB");
    }

    if (bytes >= MB)
    {
        return locale.toString(toDoubleInUnit(bytes, MB)) + QString::fromLatin1(" ")
                + QCoreApplication::translate("Utilities", "MB");
    }

    if (bytes >= KB)
    {
        return locale.toString(toDoubleInUnit(bytes, KB)) + QString::fromLatin1(" ")
                + QCoreApplication::translate("Utilities", "KB");
    }

    return locale.toString(toDoubleInUnit(bytes, 1)) + QString::fromLatin1(" ")
                    + QCoreApplication::translate("Utilities", "Bytes");
}

QString Utilities::getDecimalSizeString(long long bytes)
{
    QString language = ((MegaApplication*)qApp)->getCurrentLanguageCode();
    QLocale locale(language);

    if (bytes >= DECIMAL_TB)
    {
        return locale.toString(toDoubleInUnit(bytes, DECIMAL_TB)) + QString::fromLatin1(" ") +
               QCoreApplication::translate("Utilities", "TB");
    }

    if (bytes >= DECIMAL_GB)
    {
        return locale.toString(toDoubleInUnit(bytes, DECIMAL_GB)) + QString::fromLatin1(" ") +
               QCoreApplication::translate("Utilities", "GB");
    }

    if (bytes >= DECIMAL_MB)
    {
        return locale.toString(toDoubleInUnit(bytes, DECIMAL_MB)) + QString::fromLatin1(" ") +
               QCoreApplication::translate("Utilities", "MB");
    }

    if (bytes >= DECIMAL_KB)
    {
        return locale.toString(toDoubleInUnit(bytes, DECIMAL_KB)) + QString::fromLatin1(" ") +
               QCoreApplication::translate("Utilities", "KB");
    }

    return locale.toString(toDoubleInUnit(bytes, 1)) + QString::fromLatin1(" ") +
           QCoreApplication::translate("Utilities", "Bytes");
}

QString Utilities::getSizeStringLocalized(qint64 bytes)
{
    auto baseUnitSize = Platform::getInstance()->getBaseUnitsSize();

    static const QVector<QPair<QString, qint64>> unitsSize{
        {QLatin1String("TB"), static_cast<qint64>(std::pow(baseUnitSize, 4))},
        {QLatin1String("GB"), static_cast<qint64>(std::pow(baseUnitSize, 3))},
        {QLatin1String("MB"), static_cast<qint64>(std::pow(baseUnitSize, 2))},
        {QLatin1String("KB"), baseUnitSize},
        {QLatin1String("Bytes"), 1}
    };

    auto foundIt = std::find_if(unitsSize.constBegin(), unitsSize.constEnd(), [&bytes](const QPair<QString, qint64>& pair){
        return bytes >= pair.second;
    });

    QString language = ((MegaApplication*)qApp)->getCurrentLanguageCode();
    QLocale locale(language);

    if (foundIt != unitsSize.constEnd())
    {
        return locale.toString(toDoubleInUnit(bytes, foundIt->second)) + QString::fromLatin1(" ")
                + QCoreApplication::translate("Utilities", foundIt->first.toUtf8().constData());
    }
    else
    {
        return locale.toString(toDoubleInUnit(bytes, 1)) + QString::fromLatin1(" ")
                + QCoreApplication::translate("Utilities", "Bytes");
    }
}

int Utilities::toNearestUnit(long long bytes)
{
    unsigned long long nearestUnit = getNearestUnit(bytes);
    double inNearestUnit = toDoubleInUnit(bytes, nearestUnit);
    return static_cast<int>(inNearestUnit);
}

QString Utilities::getTranslatedSeparatorTemplate()
{
    return QCoreApplication::translate("Utilities", "%1 / %2");
}

Utilities::ProgressSize Utilities::getProgressSizes(long long transferredBytes, long long totalBytes)
{
    ProgressSize sizes;
    Q_ASSERT(totalBytes >= transferredBytes);

    if (transferredBytes >= 0 && totalBytes >= 0)
    {
        QString language = ((MegaApplication*)qApp)->getCurrentLanguageCode();
        QLocale locale(language);

        //Init on 1 for Bytes
        unsigned long long sizeToCompare(0);
        QString Units;

        if (totalBytes >= TB)
        {
            sizeToCompare = TB;
            Units = QCoreApplication::translate("Utilities", "TB");
        }
        else if (totalBytes >= GB)
        {
            sizeToCompare = GB;
            Units = QCoreApplication::translate("Utilities", "GB");
        }
        else if (totalBytes >= MB)
        {
            sizeToCompare = MB;
            Units = QCoreApplication::translate("Utilities", "MB");
        }
        else if (totalBytes >= KB)
        {
            sizeToCompare = KB;
            Units = QCoreApplication::translate("Utilities", "KB");
        }
        else
        {
            sizeToCompare = 1;
            Units = QCoreApplication::translate("Utilities", "Bytes");
        }

        sizes.transferredBytes = locale.toString( ((int)((10 * transferredBytes) / sizeToCompare))/10.0);
        sizes.totalBytes = locale.toString( ((int)((10 * totalBytes) / sizeToCompare))/10.0);
        sizes.units = QStringLiteral(" ") + Units;
    }

    return sizes;
}

QString Utilities::createSimpleUsedString(long long usedData)
{
    return createSimpleUsedStringWithoutReplacement(usedData).arg(getSizeString(usedData));
}

QString Utilities::createSimpleUsedOfString(long long usedData, long long totalData)
{
    return QCoreApplication::translate("Utilities", "%1 of %2")
        .arg(getSizeString(usedData), getSizeString(totalData));
}

QString Utilities::createSimpleUsedStringWithoutReplacement(long long usedData)
{
    return QCoreApplication::translate("Utilities", "%1 used", "", toNearestUnit(usedData));
}

QString Utilities::createCompleteUsedString(long long usedData, long long totalData, int percentage)
{
    return QCoreApplication::translate("Utilities", "%1 (%2%) of %3 used", "", toNearestUnit(usedData)).arg(
            getSizeString(usedData),
            QString::number(percentage),
            getSizeString(totalData)
            );
}

QString Utilities::extractJSONString(QString json, QString name)
{
    QString pattern = name + QString::fromUtf8("\":\"");
    const auto pos = json.indexOf(pattern);
    if (pos < 0)
    {
        return QString();
    }

    const auto end = json.indexOf(QString::fromUtf8("\""), pos + pattern.size());
    if (end < 0)
    {
        return QString();
    }

    return json.mid(pos + pattern.size(), end - pos - pattern.size());
}

QStringList Utilities::extractJSONStringList(const QString& json, const QString& name)
{
    QStringList resultList;

    QString pattern = name + QString::fromUtf8("\":[\"");
    auto startPos = json.indexOf(pattern);
    if (startPos < 0)
    {
        return resultList;
    }

    startPos += pattern.size(); // Move to the beginning of the first string

    const auto endPos = json.indexOf(QString::fromUtf8("\"]"), startPos);
    if (endPos < 0)
    {
        return resultList;
    }

    auto substr = json.mid(startPos, endPos - startPos);
    const auto parts = substr.remove(QLatin1Char('"')).split(QLatin1Char(','));

    // Trim whitespace from each part and add it to the result list
    for (const auto& part: parts)
    {
        resultList.append(part.trimmed());
    }

    return resultList;
}

long long Utilities::extractJSONNumber(QString json, QString name)
{
    QString pattern = name + QString::fromUtf8("\":");
    const auto pos = json.indexOf(pattern);
    if (pos < 0)
    {
        return 0;
    }

    auto end = pos + pattern.size();
    auto count = 0;
    while (json[end].isDigit())
    {
        end++;
        count++;
    }

    return json.mid(pos + pattern.size(), count).toLongLong();
}

QString Utilities::getDefaultBasePath()
{
        QStringList defaultPaths;
#ifdef WIN32
        defaultPaths = QStandardPaths::standardLocations(QStandardPaths::DocumentsLocation);
        if (defaultPaths.size())
        {
            return defaultPaths.at(0);
        }

        defaultPaths = QStandardPaths::standardLocations(QStandardPaths::HomeLocation);
        if (defaultPaths.size())
        {
            return defaultPaths.at(0);
        }
#else
        defaultPaths = QStandardPaths::standardLocations(QStandardPaths::HomeLocation);
        if (defaultPaths.size())
        {
            return defaultPaths.at(0);
        }

        defaultPaths = QStandardPaths::standardLocations(QStandardPaths::DocumentsLocation);
        if (defaultPaths.size())
        {
            return defaultPaths.at(0);
        }
#endif
        defaultPaths = QStandardPaths::standardLocations(QStandardPaths::DesktopLocation);
        if (defaultPaths.size())
        {
            return defaultPaths.at(0);
        }

        defaultPaths = QStandardPaths::standardLocations(QStandardPaths::DownloadLocation);
        if (defaultPaths.size())
        {
            return defaultPaths.at(0);
        }

    QDir dataDir = QDir(Preferences::instance()->getDataPath());
    QString rootPath = QDir::toNativeSeparators(dataDir.rootPath());
    if (rootPath.size() && rootPath.at(rootPath.size() - 1) == QDir::separator())
    {
        rootPath.resize(rootPath.size() - 1);
        return rootPath;
    }
    return QString();
}

QString Utilities::joinLogZipFiles(MegaApi *megaApi, const QDateTime *timestampSince, QString appenHashReference)
{
    if (!megaApi)
    {
        return QString();
    }

    QDir logDir{MegaApplication::applicationDataPath().append(QString::fromUtf8("/") + LOGS_FOLDER_LEAFNAME_QSTRING)};
    if (logDir.exists())
    {
        QString fileFormat{
            QDir::separator() +
            QString::fromUtf8("%1%2%3").arg(
                QDateTime::currentDateTimeUtc().toString(QString::fromLatin1("yyMMdd_hhmmss")),
                megaApi->getMyUser() ?
                    QString::fromUtf8("_") +
                        QString::fromUtf8(
                            std::unique_ptr<MegaUser>(megaApi->getMyUser())->getEmail()) :
                    QString::fromUtf8(""),
                !appenHashReference.isEmpty() ? QString::fromUtf8("_") + appenHashReference :
                                                QString::fromUtf8(""))};

        QFileInfo joinLogsFile(
            logDir.absolutePath().append(fileFormat).append(QString::fromUtf8(".gz")));
#ifdef _WIN32
        FILE * pFile = nullptr;
        errno_t er = _wfopen_s(&pFile, joinLogsFile.absoluteFilePath().toStdWString().c_str(), L"a+b");
        if (er)
        {
            megaApi->log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error opening file for joining log zip files (%1) : %2")
                         .arg(er).arg(joinLogsFile.filePath()).toUtf8().constData());
            pFile = nullptr; //just in case
        }

#else
        FILE * pFile = fopen(joinLogsFile.absoluteFilePath().toUtf8().constData(), "a+b");
#endif
        if (!pFile)
        {
            std::cerr << "Error opening file for joining log zip files " << std::endl;
            megaApi->log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error opening file for joining log zip files: %1").arg(joinLogsFile.filePath()).toUtf8().constData());
            return QString();
        }

        unsigned long crc, tot;
        gzinit(&crc, &tot, pFile);

        QFileInfoList logFiles = logDir.entryInfoList(QStringList() << QString::fromUtf8("MEGAsync.[0-9]*.log"), QDir::Files);
        int nLogFiles = static_cast<int>(logFiles.count());

        std::sort(logFiles.begin(),
                  logFiles.end(),
                  [](const QFileInfo& v1, const QFileInfo& v2)
                  {
                      return v1.fileName()
                                 .remove(QRegularExpression(QString::fromUtf8("[^\\d]")))
                                 .toInt() >
                             v2.fileName()
                                 .remove(QRegularExpression(QString::fromUtf8("[^\\d]")))
                                 .toInt();
                  });

        foreach (QFileInfo i, logFiles)
        {
            --nLogFiles;

            if (timestampSince)
            {
                if ( i.lastModified() < *timestampSince && i.fileName() != QString::fromUtf8("MEGAsync.0.log")) //keep at least the last log
                {
                    continue;
                }
            }

            try
            {
#ifdef _WIN32
                gzcopy(i.absoluteFilePath().toStdWString().c_str(), nLogFiles, &crc, &tot, pFile);
#else
                gzcopy(i.absoluteFilePath().toUtf8().constData(), nLogFiles, &crc, &tot, pFile);
#endif
            }
            catch (const std::exception& e)
            {
                std::cerr << "Error joining zip files for bug report " << e.what() << std::endl;
                megaApi->log(MegaApi::LOG_LEVEL_ERROR, QString::fromUtf8("Error joining zip files for bug report : %1")
                             .arg(QString::fromUtf8(e.what())).toUtf8().constData());

                fclose(pFile);
                QFile::remove(joinLogsFile.absoluteFilePath());
                return QString();
            }
        }

        fclose(pFile);
        return joinLogsFile.absoluteFilePath();
    }

    return QString();
}

QString Utilities::getReadableStringFromTs(MegaIntegerList *list)
{
    if (!list || !list->size())
    {
        return QString();
    }

    QString readableTimes;
    for (int it = qMax(0, list->size() - 3); it < list->size(); it++)//Display only the most recent 3 times
    {
        int64_t ts = list->get(it);
        QDateTime date = QDateTime::fromMSecsSinceEpoch(ts * 1000l);
        // Use the in-app language, not the system locale (SNC-6853)
        const QLocale locale(MegaSyncApp->getCurrentLanguageCode());
        readableTimes.append(locale.toString(date.date(), QLocale::LongFormat));

        if (it != list->size() - 1)
        {
            readableTimes.append(QStringLiteral(", "));
        }
    }

    return readableTimes;
}

QString Utilities::getReadablePlanFromId(int identifier, bool shortPlan)
{
    switch (identifier)
    {
        case MegaAccountDetails::ACCOUNT_TYPE_FREE:
            return QCoreApplication::translate("Utilities", "Free");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_STARTER:
            return shortPlan
                       ? QCoreApplication::translate("Utilities", "Starter")
                       : QCoreApplication::translate("Utilities", "MEGA Starter");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_BASIC:
            return shortPlan
                       ? QCoreApplication::translate("Utilities", "Basic")
                       : QCoreApplication::translate("Utilities", "MEGA Basic");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_ESSENTIAL:
            return shortPlan
                       ? QCoreApplication::translate("Utilities", "Essential")
                       : QCoreApplication::translate("Utilities", "MEGA Essential");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_LITE:
            return QCoreApplication::translate("Utilities", "Pro Lite");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_PROI:
            return QCoreApplication::translate("Utilities", "Pro I");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_PROII:
            return QCoreApplication::translate("Utilities", "Pro II");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_PROIII:
            return QCoreApplication::translate("Utilities", "Pro III");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_BUSINESS:
            return QCoreApplication::translate("Utilities", "Business");
            break;
        case MegaAccountDetails::ACCOUNT_TYPE_PRO_FLEXI:
            return QCoreApplication::translate("Utilities", "Pro Flexi");
            break;
    }

    return QString::fromUtf8("Pro");
}

void Utilities::animateFadein(QWidget *object, int msecs)
{
    animateProperty(object, msecs, "opacity", 0.0, 1.0);
}

void Utilities::animateFadeout(QWidget *object, int msecs)
{
    animateProperty(object, msecs, "opacity", 1.0, 0.0);
}

void Utilities::animatePartialFadein(QWidget *object, int msecs)
{
    animateProperty(object, msecs, "opacity", 0.5, 1.0);
}

void Utilities::animatePartialFadeout(QWidget *object, int msecs)
{
    animateProperty(object, msecs, "opacity", 1.0, 0.5);
}

void Utilities::animateProperty(QWidget *object, int msecs, const char * property, QVariant startValue, QVariant endValue, QEasingCurve curve)
{
    QGraphicsOpacityEffect *effect = new QGraphicsOpacityEffect();
    object->setGraphicsEffect(effect);
    auto animation = new QPropertyAnimation(effect, property);
    animation->setDuration(msecs);
    animation->setStartValue(startValue);
    animation->setEndValue(endValue);
    animation->setEasingCurve(curve);
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

// Returns remaining days until given Unix timestamp in seconds.
void Utilities::getDaysToTimestamp(int64_t secsTimestamps, int64_t &remainDays)
{
    // Reference timestamp shouldn't be 0
    if (!secsTimestamps)
    {
        return;
    }

    int64_t hours = 0;
    getDaysAndHoursToTimestamp(secsTimestamps, remainDays, hours);
}

// Returns remaining days / hours until given Unix timestamp in seconds.
// Note: remainingHours and remaininDays represent the same value.
// i.e. for 1 day & 3 hours remaining, remainingHours will be 27, not 3.
void Utilities::getDaysAndHoursToTimestamp(int64_t secsTimestamps, int64_t &remainDays, int64_t &remainHours)
{
    // Reference timestamp shouldn't be 0
    if (!secsTimestamps)
    {
        return;
    }

    // Get seconcs diff between now and secsTimestamps
    const auto tDiff = secsTimestamps - QDateTime::currentSecsSinceEpoch();

    // Compute in hours, then in days
    remainHours = tDiff / SECS_IN_1_HOUR;
    remainDays  = remainHours / HOURS_IN_1_DAY;
}

QString Utilities::getNonDuplicatedNodeName(MegaNode* node,
                                            MegaNode* parentNode,
                                            const QString& currentName,
                                            bool unescapeName,
                                            const QStringList& itemsBeingRenamed,
                                            const QString& localFolderToCheck)
{
    QString newName;
    QString nodeName;
    QString suffix;

    if(node->isFile())
    {
        QFileInfo fileInfo(currentName);

        auto nameSplitted = Utilities::getFilenameBasenameAndSuffix(fileInfo.fileName());
        if(nameSplitted != QPair<QString, QString>())
        {
            nodeName = nameSplitted.first;
            suffix = nameSplitted.second;
        }
        else
        {
            nodeName = fileInfo.fileName();
        }
    }
    else
    {
        nodeName = currentName;
    }

    if(unescapeName)
    {
        nodeName = QString::fromUtf8(
            MegaSyncApp->getMegaApi()->unescapeFsIncompatible(nodeName.toUtf8().constData(),
                                                              nullptr));
    }

    int counter(1);
    while(newName.isEmpty())
    {
        bool nameFound = false;
        QString suggestedName = nodeName + QString(QLatin1String("(%1)")).arg(QString::number(counter));
        if(node)
        {
            if(node->isFile() && !suffix.isEmpty())
            {
                suggestedName.append(suffix);
            }
        }

        if(!itemsBeingRenamed.contains(suggestedName, Qt::CaseInsensitive))
        {
            std::unique_ptr<MegaNodeList>nodes(MegaSyncApp->getMegaApi()->getChildren(parentNode));
            for(int index = 0; index < nodes->size(); ++index)
            {
                QString nodeName(QString::fromUtf8(nodes->get(index)->getName()));
                if(suggestedName.compare(nodeName, Qt::CaseInsensitive) == 0)
                {
                    nameFound = true;
                }
            }

            // Also reject the name if it already exists in the local folder, so it
            // won't clash when the rename syncs down to local.
            if (!nameFound && !localFolderToCheck.isEmpty())
            {
                QDir localDir(localFolderToCheck);
                const auto entries = localDir.entryList(QDir::Files | QDir::Dirs |
                                                        QDir::NoDotAndDotDot | QDir::NoSymLinks);
                for (const auto& entry: entries)
                {
                    if (suggestedName.compare(entry, Qt::CaseInsensitive) == 0)
                    {
                        nameFound = true;
                        break;
                    }
                }
            }

            if(!nameFound)
            {
                newName = suggestedName;
            }
        }

        counter++;
    }

    return newName;
}

QString Utilities::getNonDuplicatedLocalName(const QFileInfo &currentFile, bool unescapeName, const QStringList& itemsBeingRenamed)
{
    QString repeatedName;
    QString suffix = currentFile.completeSuffix();

    QString fileName;
    if(unescapeName)
    {
        fileName = QString::fromUtf8(MegaSyncApp->getMegaApi()->unescapeFsIncompatible(
            currentFile.baseName().toUtf8().constData(),
            nullptr));
    }
    else
    {
        fileName = currentFile.baseName();
    }

    QDirIterator filesIt(currentFile.path(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDirIterator::NoIteratorFlags);

    int counter(0);
    bool notFound(true);
    do
    {
        notFound = true;
        counter++;

        QString suggestedName = fileName + QString(QLatin1String("(%1)")).arg(QString::number(counter));
        if(!suffix.isEmpty())
        {
            suggestedName += QString(QLatin1String(".%1")).arg(suffix);
        }

        if(!itemsBeingRenamed.contains(suggestedName))
        {
            while (filesIt.hasNext())
            {
                QString checkFileName;

                if(unescapeName)
                {
                    checkFileName =
                        QString::fromUtf8(MegaSyncApp->getMegaApi()->unescapeFsIncompatible(
                            filesIt.fileName().toUtf8().constData(),
                            nullptr));
                }
                else
                {
                    checkFileName = filesIt.fileName();
                }

                if (checkFileName.compare(suggestedName, Qt::CaseInsensitive) == 0)
                {
                    notFound = false;
                    break;
                }

                filesIt.next();
            }
        }

    } while(!notFound);

    repeatedName = currentFile.baseName() + QString(QLatin1String("(%1)")).arg(QString::number(counter));
    if(!suffix.isEmpty())
    {
        repeatedName += QString(QLatin1String(".%1")).arg(suffix);
    }

    return repeatedName;
}

QPair<QString, QString> Utilities::getFilenameBasenameAndSuffix(const QString& fileName)
{
    QMimeDatabase db;
    const auto length = fileName.length();
    QList <QPair <int, QMimeType> > list;
    for (auto index = length; index >= 0; --index)
    {
        const auto mimes =
            db.mimeTypesForFileName(fileName.section(QLatin1String(""), index, length));
        const auto mime = mimes.isEmpty() ? QMimeType() : mimes.last();
        if (mime.isValid() && (list.isEmpty() || list.last().second != mime))
        {
            list.append({index, mime});
        }
    }

    QPair<QString, QString> result;

    if (!list.isEmpty())
    {
#ifdef Q_OS_LINUX
        result = qMakePair<QString, QString>(fileName.left(list.last().first), fileName.mid(list.last().first));
#else
        result = qMakePair<QString, QString>(fileName.left(list.last().first - 1), fileName.mid(list.last().first - 1));
#endif
    }
    else
    {
        QFileInfo fi(fileName);
        QString suffix(fi.completeSuffix());
        result = qMakePair<QString, QString>(
            fi.baseName(),
            !suffix.isEmpty() ? suffix.prepend(QChar::fromLatin1('.')) : QString());
    }

    return result;
}

void Utilities::upgradeClicked()
{
    QUrl url;
    int accountType = Preferences::instance()->accountType();
    if(accountType == Preferences::ACCOUNT_TYPE_STARTER
        || accountType == Preferences::ACCOUNT_TYPE_BASIC
        || accountType == Preferences::ACCOUNT_TYPE_ESSENTIAL)
    {
        url = ServiceUrls::instance()->getSmallProUrl();
    }
    else
    {
        url = ServiceUrls::instance()->getProUrl();
    }
    openUrl(url);

    MegaSyncApp->getStatsEventHandler()->sendTrackedEvent(
        AppStatsEvents::EventType::UPGRADE_ACCOUNT_CLICKED,
        true);
}

QString Utilities::getNodePath(MegaTransfer* transfer)
{
    if (transfer->getPath() != nullptr)
    {
        return QString::fromUtf8(transfer->getPath());
    }
    return QString::fromUtf8(transfer->getParentPath()) + QString::fromUtf8(transfer->getFileName());
}

// Start of case sensitivity detection logic
Qt::CaseSensitivity Utilities::isCaseSensitive(const QString& folder)
{
    Qt::CaseSensitivity caseSensitivity(Qt::CaseInsensitive);

    // Use a uniquely-named probe directory created exclusively by QTemporaryDir, rather
    // than the fixed ".case_sensitive" name: a predictable name could already exist with
    // user data, and the cleanup below must only ever delete a directory we just created
    // ourselves, never something that was already there.
    // Every refusal below falls back to the default answer. Say why: a sync whose ignore
    // rules match with the wrong case sensitivity must be traceable to its cause in the log.
    const auto logRefusal = [&folder](const QString& reason)
    {
        MegaApi::log(
            MegaApi::LOG_LEVEL_WARNING,
            QString::fromUtf8("isCaseSensitive: %1 in %2: assuming a case-insensitive folder")
                .arg(reason, folder)
                .toUtf8()
                .constData());
    };

    QTemporaryDir probeDir(folder + QDir::separator() + QLatin1String(".case_sensitive-XXXXXX"));
    if (!probeDir.isValid())
    {
        logRefusal(
            QString::fromUtf8("cannot create the probe folder (%1)").arg(probeDir.errorString()));
        return caseSensitivity;
    }
    // We remove the probe ourselves below, anchored to a verified descriptor/handle, not via
    // QTemporaryDir's own destructor/remove(), which deletes recursively by re-resolved path.
    probeDir.setAutoRemove(false);

    // Whichever way this function returns, the probe is not left behind: once every handle or
    // descriptor below is closed, it is removed by path if it is still there. This removal is
    // not recursive, so it can only remove an empty directory or, on Windows, a link itself:
    // never content, and never what a link points to.
    // On Windows, every path handed to the Win32 calls below goes through
    // WindowsFileAttributePath::prepare(): QTemporaryDir creates the probe through the
    // extended-length namespace, so it exists even when the sync folder brings the path past
    // MAX_PATH, and a plain path would then fail every open and the removal at exit.
    const auto removeEmptyProbe = qScopeGuard(
        [&probeDir]()
        {
#ifdef _WIN32
            RemoveDirectoryW(
                WindowsFileAttributePath::prepare(probeDir.path()).toStdWString().c_str());
#else
            ::rmdir(QFile::encodeName(probeDir.path()).constData());
#endif
        });

#ifdef _WIN32
    // QTemporaryDir::remove() (and plain path-based deletes in general) re-resolve the path
    // at delete time: the probe could be renamed away and replaced with a junction/symlink
    // in the window between creation and cleanup, and the delete would then land on whatever
    // that junction points at. Close that window by opening a handle to the probe right after
    // creation, with a share mode that denies rename/delete to any other handle, and holding
    // it for the probe's whole lifetime: the directory cannot change while we hold it, and
    // the final removal happens through that same handle rather than by re-resolving the path.
    const std::wstring probePathW =
        WindowsFileAttributePath::prepare(probeDir.path()).toStdWString();
    HANDLE probeHandle = CreateFileW(probePathW.c_str(),
                                     DELETE | FILE_LIST_DIRECTORY,
                                     FILE_SHARE_READ,
                                     nullptr,
                                     OPEN_EXISTING,
                                     FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                                     nullptr);
    if (probeHandle == INVALID_HANDLE_VALUE)
    {
        const DWORD openError = GetLastError();
        // We cannot tell whether this failed for an ordinary reason or because the path was
        // just replaced, so do NOT fall back to a recursive path-based delete here: only the
        // non-recursive removal at exit applies.
        logRefusal(QString::fromUtf8("cannot open the probe folder (error %1)").arg(openError));
        return caseSensitivity;
    }

    // FILE_FLAG_OPEN_REPARSE_POINT means this opens the link itself rather than following it
    // if the path is somehow already a reparse point, so this check is trustworthy: refuse to
    // touch anything that isn't the plain directory we just created.
    BY_HANDLE_FILE_INFORMATION probeInfo{};
    if (!GetFileInformationByHandle(probeHandle, &probeInfo) ||
        !(probeInfo.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (probeInfo.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        // Nothing is created in it nor deleted from it: only the non-recursive removal at exit
        // applies.
        logRefusal(QString::fromUtf8("the probe folder is not a plain directory"));
        CloseHandle(probeHandle);
        return caseSensitivity;
    }

    QDir tempPath(probeDir.path());

    Platform::getInstance()->setHidden(tempPath.absolutePath());

    // CREATE_NEW only succeeds if we are the ones bringing this name into existence (it fails
    // for an existing file OR an existing reparse point of any kind), so success here is proof
    // we own the entry and may delete it below; a failure means something else already existed
    // at that name and must be left untouched.
    // DELETE is requested up front (not just GENERIC_WRITE): FileDispositionInfo below needs it
    // on the handle, and access rights cannot be added to a handle after it has been opened.
    auto createExclusive = [](const QString& path) -> HANDLE
    {
        const std::wstring pathW = WindowsFileAttributePath::prepare(path).toStdWString();
        return CreateFileW(pathW.c_str(),
                           GENERIC_WRITE | DELETE,
                           FILE_SHARE_READ,
                           nullptr,
                           CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    };

    HANDLE lowerHandle = createExclusive(tempPath.absoluteFilePath(QLatin1String("mega")));
    HANDLE upperHandle = createExclusive(tempPath.absoluteFilePath(QLatin1String("MEGA")));

    // On a case-insensitive filesystem, "MEGA" collides with the already-created "mega" and
    // CREATE_NEW makes the second create fail instead of silently reusing/truncating it.
    caseSensitivity = (lowerHandle != INVALID_HANDLE_VALUE && upperHandle != INVALID_HANDLE_VALUE) ?
                          Qt::CaseSensitive :
                          Qt::CaseInsensitive;

    // Delete only through the handle each create call itself returned, so we only ever remove
    // an entry we just exclusively created, never something that was already there.
    auto deleteThroughHandle = [](HANDLE handle, const char* what)
    {
        if (handle == INVALID_HANDLE_VALUE)
        {
            return;
        }
        FILE_DISPOSITION_INFO info{};
        info.DeleteFile = TRUE;
        if (!SetFileInformationByHandle(handle, FileDispositionInfo, &info, sizeof(info)))
        {
            MegaApi::log(
                MegaApi::LOG_LEVEL_WARNING,
                QString::fromUtf8("isCaseSensitive: failed to mark %1 for deletion, error %2")
                    .arg(QString::fromUtf8(what))
                    .arg(GetLastError())
                    .toUtf8()
                    .constData());
        }
        CloseHandle(handle);
    };
    deleteThroughHandle(lowerHandle, "probe file");
    deleteThroughHandle(upperHandle, "probe file");
    // If a probe file is still held open elsewhere, the directory is not empty yet and this
    // fails: the non-recursive removal at exit then tries once more.
    deleteThroughHandle(probeHandle, "probe directory");
#else
    // Same principle on Linux/macOS: open the probe by descriptor with O_NOFOLLOW (refuses if
    // it is already a symlink) and do every subsequent operation relative to that descriptor
    // instead of by re-resolving the path, so replacing the probe with a symlink afterwards
    // cannot affect us. O_EXCL on the create calls also means we only ever succeed on a name
    // we create ourselves, never one that already existed.
    const QByteArray probePathUtf8 = QFile::encodeName(probeDir.path());
    int probeFd = ::open(probePathUtf8.constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY);
    if (probeFd < 0)
    {
        // As on Windows: we cannot tell an ordinary failure from a changed path here, so do
        // not fall back to a recursive path-based delete: only the non-recursive removal at
        // exit applies.
        const int openError = errno;
        logRefusal(QString::fromUtf8("cannot open the probe folder (error %1)").arg(openError));
        return caseSensitivity;
    }

    struct stat probeStat
    {};

    // Opening with O_NOFOLLOW rejects links, so this is the directory QTemporaryDir just
    // created or, at worst, an ordinary directory put at that name meanwhile. Nothing below
    // trusts the name again: the probe files are created with O_EXCL (never an existing
    // entry), unlinked only while their name still resolves to the inode each create
    // returned, and the directory is removed only after its identity is checked again under
    // the parent, non-recursively. Its owner and mode are deliberately not required to be
    // this user's and 0700: filesystems mounted with a fixed owner or mode (CIFS, NFS with
    // squashing, FAT, exFAT, NTFS) report neither as requested, and the answer must still be
    // probed there.
    if (fstat(probeFd, &probeStat) != 0)
    {
        const int statError = errno;
        logRefusal(QString::fromUtf8("cannot inspect the probe folder (error %1)").arg(statError));
        ::close(probeFd);
        return caseSensitivity;
    }
    if (!S_ISDIR(probeStat.st_mode))
    {
        logRefusal(QString::fromUtf8("the probe folder is not a directory"));
        ::close(probeFd);
        return caseSensitivity;
    }

    Platform::getInstance()->setHidden(probeDir.path());

    // O_EXCL only succeeds if we are the ones bringing this name into existence (it fails for
    // an existing file OR an existing symlink). Leave existing entries untouched and keep
    // successful descriptors open so their identities can also be checked during cleanup.
    int lowerFd = openat(probeFd, "mega", O_CREAT | O_WRONLY | O_NOFOLLOW | O_EXCL, 0600);
    int upperFd = openat(probeFd, "MEGA", O_CREAT | O_WRONLY | O_NOFOLLOW | O_EXCL, 0600);

    // On a case-insensitive filesystem, "MEGA" collides with the already-created "mega" and
    // O_EXCL makes the second create fail instead of silently reusing/truncating it.
    caseSensitivity = (lowerFd >= 0 && upperFd >= 0) ? Qt::CaseSensitive : Qt::CaseInsensitive;

    // Unlink only the names we just exclusively created ourselves, and only if the name still
    // resolves to the exact inode our descriptor refers to.
    auto unlinkOwned = [probeFd](int createdFd, const char* name)
    {
        if (createdFd < 0)
        {
            return;
        }

        struct stat createdStat
        {};

        struct stat currentStat
        {};

        if (fstat(createdFd, &createdStat) == 0 &&
            fstatat(probeFd, name, &currentStat, AT_SYMLINK_NOFOLLOW) == 0 &&
            currentStat.st_dev == createdStat.st_dev && currentStat.st_ino == createdStat.st_ino)
        {
            unlinkat(probeFd, name, 0);
        }
        ::close(createdFd);
    };
    unlinkOwned(lowerFd, "mega");
    unlinkOwned(upperFd, "MEGA");
    ::close(probeFd);

    // A directory can only be unlinked by name via its parent. Re-check identity immediately
    // before doing so, so a last-moment change to the probe's name under the parent is not
    // blindly followed into AT_REMOVEDIR. Like the removal at exit, AT_REMOVEDIR is not
    // recursive and never removes a link.
    const QByteArray parentPathUtf8 = QFile::encodeName(folder);
    int parentFd = ::open(parentPathUtf8.constData(), O_DIRECTORY | O_RDONLY);
    if (parentFd >= 0)
    {
        const QByteArray probeNameUtf8 = QFile::encodeName(QFileInfo(probeDir.path()).fileName());

        struct stat recheckStat
        {};

        if (fstatat(parentFd, probeNameUtf8.constData(), &recheckStat, AT_SYMLINK_NOFOLLOW) == 0 &&
            recheckStat.st_dev == probeStat.st_dev && recheckStat.st_ino == probeStat.st_ino)
        {
            unlinkat(parentFd, probeNameUtf8.constData(), AT_REMOVEDIR);
        }
        ::close(parentFd);
    }
#endif

    return caseSensitivity;
}

// End of case sensitivity detection logic
/////////////////////////////////////////////////////
bool Utilities::isBusinessAccount()
{
    int accountType = Preferences::instance()->accountType();
    return accountType == Preferences::ACCOUNT_TYPE_BUSINESS
            || accountType == Preferences::ACCOUNT_TYPE_PRO_FLEXI;
}

QFuture<bool> Utilities::openUrl(QUrl url)
{
    return QtConcurrent::run(QDesktopServices::openUrl, url);
}

void Utilities::openAppDataPath()
{
    Platform::getInstance()->showInFolder(MegaApplication::applicationDataPath());
}

void Utilities::openInMega(MegaHandle handle)
{
    auto api (MegaSyncApp->getMegaApi());
    if (api)
    {
        std::unique_ptr<MegaNode> node (api->getNodeByHandle(handle));
        if (node)
        {
            auto deviceID = QString::fromUtf8(api->getDeviceId());
            std::unique_ptr<char[]> h (node->getBase64Handle());
            if(h)
            {
                openUrl(ServiceUrls::getOpenInMegaUrl(deviceID, QString::fromLatin1(h.get())));
            }
        }
    }
}

void Utilities::openBackupCenter()
{
    openUrl(ServiceUrls::getDeviceCenterUrl());
}

bool Utilities::isLocalFolderWritable(const QString& path)
{
    if (path.isEmpty())
    {
        return false;
    }

    // QDir::filePath() normalises the separators to '/' and takes care of a trailing one.
    // That normalisation is required: QTemporaryFile resolves its template through
    // QFileSystemEntry, which only treats "X:" or a leading '/' as absolute. A native UNC
    // path ("\\server\share") therefore looks relative to it and gets joined onto the process
    // working directory, so the probe would fail on any network share (SNC-6919).
    QTemporaryFile test(QDir(path).filePath(QLatin1String(".XXXXXX")));
    return test.open();
}

QString Utilities::getCommonPath(const QString &path1, const QString &path2, bool cloudPaths)
{
    QString ret;
    QString firstPath;
    QString secondPath;

    if(path1 < path2)
    {
        firstPath = cloudPaths ? path1 : QDir::toNativeSeparators(path1);
        secondPath = cloudPaths ? path2 : QDir::toNativeSeparators(path2);
    }
    else
    {
        firstPath = cloudPaths ? path2 : QDir::toNativeSeparators(path2);
        secondPath = cloudPaths ? path1 : QDir::toNativeSeparators(path1);
    }

    QString separator = cloudPaths ? QLatin1String("/") : QString(QDir::separator());
    if(!firstPath.endsWith(separator))
    {
        firstPath.append(separator);
    }

    if(!secondPath.endsWith(separator))
    {
        secondPath.append(separator);
    }
    if (firstPath == secondPath)
    {
        return path1;
    }
    int index = 1;
    while (firstPath.mid(0, index) == secondPath.mid(0, index))
    {
        ret = firstPath.mid(0, index);
        index++;
    }

    //Just in case the folder path contains common characters but they are not the same
    //EXAMPLE and EXAMPLE_1 for example
    //If ret does not end with a separator it is because folders are not the same
    if(!ret.endsWith(separator))
    {
        auto splittedPath = ret.split(separator);
        if(!splittedPath.isEmpty())
        {
            ret.remove(ret.lastIndexOf(separator) + 1,splittedPath.last().length());
        }
    }

    if (ret.endsWith(separator) && ret != separator)
    {
        ret = ret.remove(ret.length() - 1, 1);
    }

    return ret;
}

const QString Utilities::getPlatformProps(const QString sourceStyleSheet)
{
    QString prefix;
#if defined(Q_OS_MACOS)
    prefix = QStringLiteral("/* macOS */\n"
                            "* { font-family: Inter;}\n");
#elif defined(Q_OS_WIN)
    prefix = QStringLiteral("/* Windows */\n"
                            "* { font-family: Lato; }\n");
#else
    prefix = QStringLiteral("/* Linux */\n"
                            "* { font-family: Inter; }\n");
#endif

    const QString qss = prefix + sourceStyleSheet;
    return qss;
}

bool Utilities::isIncommingShare(MegaNode *node)
{
    if (!node)
    {
        return false;
    }

    // checkAccessErrorExtended passes the ownership of the error to the caller.
    std::unique_ptr<MegaError> accessError(
        MegaSyncApp->getMegaApi()->checkAccessErrorExtended(node, MegaShare::ACCESS_OWNER));

    return accessError && accessError->getErrorCode() != MegaError::API_OK;
}

bool Utilities::isHeartbeatTimeoutEvent(const MegaEvent* event, bool& isCsChannel)
{
    if (event->getType() != MegaEvent::EVENT_NETWORK_ACTIVITY ||
        event->getNumber("activity_type") != MegaEvent::REQUEST_ERROR ||
        event->getNumber("error_code") != MegaError::LOCAL_ETIMEOUT)
    {
        return false;
    }

    isCsChannel = event->getNumber("channel") == MegaEvent::CS;
    return true;
}

int Utilities::getNodeAccess(MegaHandle handle)
{
    auto node = std::unique_ptr<MegaNode>(MegaSyncApp->getMegaApi()->getNodeByHandle(handle));
    return getNodeAccess(node.get());
}

int Utilities::getNodeAccess(MegaNode* node)
{
    if (node)
    {
        return MegaSyncApp->getMegaApi()->getAccess(node);
    }
    else
    {
        return MegaShare::ACCESS_UNKNOWN;
    }
}

QString Utilities::getNodeStringAccess(int access)
{
    switch (access)
    {
        case MegaShare::ACCESS_READ:
        {
            return QCoreApplication::translate("IncomingShareAccess", "Read-only");
        }
        case MegaShare::ACCESS_READWRITE:
        {
            return QCoreApplication::translate("IncomingShareAccess", "Read and write");
        }
        case MegaShare::ACCESS_FULL:
        {
            return QCoreApplication::translate("IncomingShareAccess", "Full access");
        }
        case MegaShare::ACCESS_OWNER:
        {
            return QCoreApplication::translate("IncomingShareAccess", "Owner");
        }
        default:
        {
            return QCoreApplication::translate("IncomingShareAccess", "Unknown");
        }
    }
}

QIcon Utilities::getNodeAccessIcon(int access)
{
    switch (access)
    {
        case MegaShare::ACCESS_READ:
        {
            return getIcon(QLatin1String("eye"),
                           AttributeType::SMALL | AttributeType::THIN | AttributeType::OUTLINE);
        }
        case MegaShare::ACCESS_READWRITE:
        {
            return getIcon(QLatin1String("pen-1"),
                           AttributeType::SMALL | AttributeType::THIN | AttributeType::OUTLINE);
        }
        case MegaShare::ACCESS_FULL:
        {
            return getIcon(QLatin1String("star"),
                           AttributeType::SMALL | AttributeType::THIN | AttributeType::OUTLINE);
        }
        case MegaShare::ACCESS_OWNER:
        default:
        {
            return QIcon();
        }
    }
}

Utilities::HandlesTypes Utilities::getHandlesType(const QList<MegaHandle>& handles)
{
    HandlesTypes type;

    for (const auto& handle: handles)
    {
        std::unique_ptr<MegaNode> node(MegaSyncApp->getMegaApi()->getNodeByHandle(handle));
        if (node)
        {
            type |= node->isFile() ? HandlesType::FILES : HandlesType::FOLDERS;
        }

        if (type & (HandlesType::FILES & HandlesType::FOLDERS))
        {
            break;
        }
    }

    return type;
}

bool Utilities::hourHasChanged(qint64 date1, qint64 date2)
{
    QDateTime dateTime1 = QDateTime::fromSecsSinceEpoch(date1);
    QDateTime dateTime2 = QDateTime::fromSecsSinceEpoch(date2);
    if (dateTime1.date() != dateTime2.date())
    {
        return true;
    }

    return dateTime1.time().hour() != dateTime2.time().hour();
}

bool Utilities::dayHasChangedSince(qint64 msecs)
{
    QDate currentDate = QDateTime::currentDateTime().date();
    QDate lastExecutionDate = QDateTime::fromMSecsSinceEpoch(msecs).date();
    return lastExecutionDate.daysTo(currentDate) > 0;
}

bool Utilities::monthHasChangedSince(qint64 msecs)
{
    QDate currentDate = QDateTime::currentDateTime().date();
    QDate lastExecutionDate = QDateTime::fromMSecsSinceEpoch(msecs).date();
    return lastExecutionDate.month() < currentDate.month();
}

QString Utilities::getTranslatedError(const MegaError* error)
{
    return QCoreApplication::translate("MegaError", error->getErrorString());
}

std::shared_ptr<MegaError> Utilities::removeRemoteFile(const MegaNode* node,
                                                       const QString& preparedBinFolderPath)
{
    std::shared_ptr<MegaError> error;

    if(node)
    {
        error = preparedBinFolderPath.isEmpty() ?
                    MoveToMEGABin()(node->getHandle(), QLatin1String(""), true) :
                    MoveToMEGABin()(node->getHandle(), preparedBinFolderPath);
    }

    return error;
}

std::shared_ptr<MegaError> Utilities::removeRemoteFile(const QString& path)
{
    std::unique_ptr<MegaNode>fileNode(MegaSyncApp->getMegaApi()->getNodeByPath(path.toStdString().c_str()));
    return removeRemoteFile(fileNode.get());
}

std::shared_ptr<MegaError> Utilities::removeSyncRemoteFile(const QString& path)
{
    std::unique_ptr<MegaNode> fileNode(
        MegaSyncApp->getMegaApi()->getNodeByPath(path.toStdString().c_str()));
    return removeSyncRemoteFile(fileNode.get());
}

std::shared_ptr<MegaError> Utilities::removeSyncRemoteFile(const MegaNode* node)
{
    std::shared_ptr<MegaError> error;

    if (node)
    {
        error = MoveToMEGABin()(node->getHandle(), QLatin1String("SyncDebris"), true);
    }

    return error;
}

bool Utilities::removeLocalFile(const QString& path, const MegaHandle& syncId)
{
    bool result(false);

    QFile file(path);
    if (file.exists())
    {
        if(syncId != INVALID_HANDLE)
        {
            MegaApiSynchronizedRequest::runRequestWithResult(&MegaApi::moveToDebris,
                MegaSyncApp->getMegaApi(),
                [&](
                    MegaRequest*, MegaError* e)
                {
                    //In case of error, move to OS trash
                    if(e->getErrorCode() != MegaError::API_OK)
                    {
                        MegaApi::log(MegaApi::LOG_LEVEL_ERROR,
                            QString::fromUtf8("Unable to move file to debris: %1. Error: %2")
                                .arg(path, Utilities::getTranslatedError(e))
                                .toUtf8()
                                .constData());
                        result = QFile::moveToTrash(path);

#ifdef Q_OS_WIN
                        //When the file has no rights, the QFile::moveToTrash fails on Windows
                        if(result && file.exists())
                        {
                            result = false;
                        }
#endif
                    }
                    else
                    {
                        result = true;
                    }
                },path.toStdString().c_str(),
                syncId);
        }
        else
        {
            result = QFile::moveToTrash(path);

#ifdef Q_OS_WIN
            //When the file has no rights, the QFile::moveToTrash fails on Windows
            if(result && file.exists())
            {
                result = false;
            }
#endif
        }
    }

    return result;
}

bool Utilities::restoreNode(MegaNode* node,
                            MegaApi* megaApi,
                            bool async,
                            std::function<void(MegaRequest*, MegaError*)> finishFunc)
{
    if (!node)
    {
        return false;
    }

    auto newParent = std::unique_ptr<MegaNode>(megaApi->getNodeByHandle(node->getRestoreHandle()));

    if (!newParent)
    {
        return false;
    }

    auto moveAnswer = [finishFunc](MegaRequest* request, MegaError* e) {
        if (finishFunc)
        {
            finishFunc(request, e);
        }
    };

    if (async)
    {
        auto listener =
            RequestListenerManager::instance().registerAndGetSynchronousFinishListener(moveAnswer);

        megaApi->moveNode(node, newParent.get(), listener.get());
    }
    else
    {
        MegaApiSynchronizedRequest::runRequestLambdaWithResult(
            [moveAnswer](MegaNode* node, MegaNode* targetNode, MegaRequestListener* listener) {
                MegaSyncApp->getMegaApi()->moveNode(node, targetNode, listener);
            },
            megaApi,
            moveAnswer,
            node,
            newParent.get());
    }

    return true;
}

bool Utilities::restoreNode(const char* nodeName,
                            const char* nodeDirectoryPath,
                            MegaApi* megaApi,
                            std::function<void(MegaRequest*, MegaError*)> finishFunc)
{
    std::unique_ptr<MegaNode> directoryNode(megaApi->getNodeByPath(nodeDirectoryPath));
    if (directoryNode)
    {
        MegaNode* rubbishNodeToRestore(nullptr);
        std::unique_ptr<MegaNodeList> rubbishNodes(
            MegaSyncApp->getMegaApi()->getChildren(MegaSyncApp->getRubbishNode().get()));
        for (auto index = 0; index < rubbishNodes->size(); ++index)
        {
            auto rubbishNode(rubbishNodes->get(index));
            if (rubbishNode)
            {
                if (rubbishNode->getRestoreHandle() == directoryNode->getHandle() &&
                    strcmp(nodeName, rubbishNode->getName()) == 0)
                {
                    if (!rubbishNodeToRestore ||
                        rubbishNodeToRestore->getCreationTime() < rubbishNode->getCreationTime())
                    {
                        rubbishNodeToRestore = rubbishNode;
                    }
                }
            }
        }

        if (rubbishNodeToRestore)
        {
            return restoreNode(rubbishNodeToRestore, megaApi, false, finishFunc);
        }

        return false;
    }
    else
    {
        QFileInfo directoryInfo(QString::fromUtf8(nodeDirectoryPath));
        return restoreNode(directoryInfo.fileName().toStdString().c_str(),
                           directoryInfo.path().toStdString().c_str(),
                           megaApi,
                           finishFunc);
    }
}

long long Utilities::getSystemsAvailableMemory()
{
    long long availMemory = 0;
#ifdef _WIN32
    MEMORYSTATUSEX statex;
    memset(&statex, 0, sizeof (statex));
    statex.dwLength = sizeof (statex);
    if (GlobalMemoryStatusEx(&statex))
    {
        availMemory = std::min(statex.ullAvailPhys, statex.ullTotalVirtual);
    }
    else
    {
        std::cerr << "Error getting RAM usage info" << std::endl;
    }
#else
    long long pages = sysconf(_SC_PHYS_PAGES);
    long long page_size = sysconf(_SC_PAGE_SIZE);
    availMemory = (pages * page_size);
#endif
    return availMemory;
}

void Utilities::sleepMilliseconds(unsigned int milliseconds)
{
#ifdef WIN32
    Sleep(milliseconds);
#else
    // usleep accepts unsigned int argument.
    //Init to max allowed value, will be changed only if no overflow
    unsigned int usecs(std::numeric_limits<unsigned int>::max());

    // Avoid overflow. If no overflow, use passed value.
    if (milliseconds < (usecs/MSEC_IN_1_SEC))
    {
        usecs = milliseconds * MSEC_IN_1_SEC;
    }

    // Call safely
    usleep(usecs);
#endif
}

int Utilities::partPer(long long part, long long total, uint ref)
{
    return partPer(static_cast<long double>(part), static_cast<long double>(total), ref);
}

int Utilities::partPer(long double part, long double total, uint ref)
{
    // Use maximum precision
    long double partd(part);
    long double totald(total);
    long double refd(ref);

    // We can safely cast because the result should reasonably fit in an int.
    return (static_cast<int>((partd * refd) / totald));
}

bool Utilities::isNodeNameValid(const QString& name)
{
    QString trimmedName (name.trimmed());
    return !trimmedName.isEmpty() && !trimmedName.contains(FORBIDDEN_CHARS_RX);
}

bool Utilities::shouldDisplayUpgradeButton(const bool isTransferOverquota)
{
    auto preferences = Preferences::instance();
    const int storageState = preferences->getStorageState();
    if (preferences->accountType() == Preferences::ACCOUNT_TYPE_FREE)
    {
        return true;
    }
    else if (storageState == MegaApi::STORAGE_STATE_PAYWALL ||
             storageState == MegaApi::STORAGE_STATE_RED ||
             storageState == MegaApi::STORAGE_STATE_ORANGE)
    {
        return true;
    }
    else if (isTransferOverquota)
    {
        return true;
    }

    return false;
}

void Utilities::propagateCustomEvent(QEvent::Type type)
{
    const auto topWidgets = QApplication::topLevelWidgets();
    for (QWidget* topW: topWidgets)
    {
        const auto children(topW->findChildren<QObject*>());

        for (QObject* child: children)
        {
            QApplication::postEvent(child, new QEvent(type));
        }

        QApplication::postEvent(topW, new QEvent(type));
    }
}

QString Utilities::getFileHash(const QString& filePath)
{
    QFile file(filePath);

    // Verify precondition: the file must exist and be readable
    if (!QFile::exists(filePath) || (!file.open(QIODevice::ReadOnly)))
    {
        // Opening failed
        return QString::fromLatin1("");
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buffer;

    while (!file.atEnd())
    {
        buffer = file.read(FILE_READ_BUFFER_SIZE);
        hash.addData(buffer);
    }

    file.close();

    QByteArray resultHash = hash.result();
    QString hashString = QString::fromUtf8(resultHash.toHex());

    return hashString;
}

QString Utilities::decodeUnicodeEscapes(const QString& input)
{
    QString out;
    out.reserve(input.size());

    QChar c = u'\\';
    QChar u = u'u';

    for (int i = 0; i < input.size();)
    {
        if (input[i] == c && i + 5 < input.size() && input[i + 1] == u)
        {
            bool ok = false;
            ushort code = input.mid(i + 2, 4).toUShort(&ok, 16);

            if (ok)
            {
                out.append(QChar(code));
                i += 6;
                continue;
            }
        }
        out.append(input[i++]);
    }
    return out;
}

QString Utilities::toPrice(double value, const QString& currencySymbol, bool showRemark)
{
    // Build locale: it is necessary to build it like this because using QLocale::system()
    // ignores the precision when using toCurrencyString.
    const QLocale locale(QLocale().language(), QLocale().territory());
    const int precision(std::fmod(std::abs(value), 1.) > 0. ? 2 : 0);

    auto price(locale.toCurrencyString(value, currencySymbol, precision));
    if (showRemark)
    {
        price += QLatin1Char('*');
    }
    return price;
}

void MegaListenerFuncExecuter::setExecuteInAppThread(bool executeInAppThread)
{
    mExecuteInAppThread = executeInAppThread;
}

void MegaListenerFuncExecuter::onRequestFinish(MegaApi *api, MegaRequest *request, MegaError *e)
{
    if (mExecuteInAppThread)
    {
        std::unique_ptr<MegaRequest> requestCopy(request->copy());
        std::unique_ptr<MegaError> errorCopy(e->copy());
        QObject temporary;
        QObject::connect(
            &temporary,
            &QObject::destroyed,
            qApp,
            [this, api, requestCopy = std::move(requestCopy), errorCopy = std::move(errorCopy)]()
            {
                if (onRequestFinishCallback)
                {
                    onRequestFinishCallback(api, requestCopy.get(), errorCopy.get());
                }

                if (mAutoremove)
                {
                    delete this;
                }
            },
            Qt::QueuedConnection);
    }
    else
    {
        if (onRequestFinishCallback)
        {
            onRequestFinishCallback(api, request, e);
        }

        if (mAutoremove)
        {
            delete this;
        }
    }
}

WrappedNode::WrappedNode(TransferOrigin from, MegaNode* node, bool undelete):
    WrappedNode(from, std::shared_ptr<MegaNode>(node), undelete)
{}

WrappedNode::WrappedNode(TransferOrigin from, std::shared_ptr<MegaNode> node, bool undelete):
    mTransfersFrom(from),
    mNode(node),
    mUndelete(undelete)
{
    qRegisterMetaType<QQueue<WrappedNode>>("QQueue<WrappedNode>");
}

TimeInterval::TimeInterval(long long secs, bool secondPrecision)
    : useSecondPrecision(secondPrecision)
{
    days = static_cast<int>(secs / SECS_IN_1_DAY);
    hours = static_cast<int>(secs / SECS_IN_1_HOUR) % HOURS_IN_1_DAY;
    minutes = static_cast<int>((secs / SECS_IN_1_MIN) % SECS_IN_1_MIN);
    seconds = static_cast<int>(secs % SECS_IN_1_MIN);
}

TimeInterval& TimeInterval::operator=(const TimeInterval& other)
{
    days = other.days;
    hours = other.hours;
    minutes = other.minutes;
    seconds = other.seconds;
    useSecondPrecision = other.useSecondPrecision;
    return *this;
}
