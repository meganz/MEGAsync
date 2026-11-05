#include "ApiImageLabel.h"

#include "Utilities.h"

#include <QPainter>
#include <QRegularExpression>

namespace
{
constexpr int DownloadTimeout = 5000;
const QLatin1String IMAGE_NAME_PREFIX(".");
const QLatin1String HIGH_RESOLUTION_SUFFIX("@2x");
const QLatin1String HIGH_RESOLUTION_SUFFIX_REGEXP("@2x$");
const qreal HIGH_RESOLUTION_PIXEL_RATIO(2.0);
const int IMAGE_FILENAME_INDEX(0);

QString imageBaseName(const QString& url)
{
    return QFileInfo(url).fileName().split(IMAGE_NAME_PREFIX).at(IMAGE_FILENAME_INDEX);
}
}

ApiImageLabel::ApiImageLabel(QWidget* parent):
    QLabel(parent),
    mDownloader(std::make_unique<ImageDownloader>(DownloadTimeout))
{
    connect(mDownloader.get(),
            &ImageDownloader::downloadFinished,
            this,
            &ApiImageLabel::onDownloadFinished);
    connect(mDownloader.get(),
            &ImageDownloader::downloadFinishedWithError,
            this,
            &ApiImageLabel::onDownloadError);
}

void ApiImageLabel::setImageUrl(QString url)
{
    // Prefer downscaling the @2x image over upscaling the 1x one on any HiDPI ratio
    // (fractional ratios such as 1.25 or 1.5 are common).
    if (Utilities::getDevicePixelRatio() > 1.0)
    {
        QString imageName = imageBaseName(url);
        if (!imageName.contains(QRegularExpression(HIGH_RESOLUTION_SUFFIX_REGEXP)))
        {
            url.replace(imageName, imageName + HIGH_RESOLUTION_SUFFIX);
        }
    }

    mDownloader->downloadImage(url);
}

void ApiImageLabel::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);

    if (!mImage.isNull())
    {
        // Compare and place in logical pixels: a @2x image is tagged with its pixel ratio.
        const QSize imageSize(mImage.deviceIndependentSize().toSize());
        if (imageSize.width() < size().width() && imageSize.height() < size().height())
        {
            QRect labelRect(QPoint(0, 0), size());
            QRect imageRect(QPoint(0, 0), imageSize);
            imageRect.moveCenter(labelRect.center());

            painter.drawImage(imageRect, mImage, mImage.rect());
        }
        else
        {
            painter.drawImage(QRect(QPoint(0, 0), size()), mImage, mImage.rect());
        }
    }
}

void ApiImageLabel::onDownloadFinished(const QImage& image, const QString& imageUrl)
{
    mImage = image;
    if (imageBaseName(imageUrl).contains(QRegularExpression(HIGH_RESOLUTION_SUFFIX_REGEXP)))
    {
        mImage.setDevicePixelRatio(HIGH_RESOLUTION_PIXEL_RATIO);
    }
    emit imageReady(true);
}

void ApiImageLabel::onDownloadError(const QString&,
                                    ImageDownloader::Error,
                                    QNetworkReply::NetworkError)
{
    mImage = QImage();
    emit imageReady(false);
}

const QImage& ApiImageLabel::image() const
{
    return mImage;
}
