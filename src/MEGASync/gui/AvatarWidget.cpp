#include "AvatarWidget.h"

#include "Avatar.h"

#include <QFileInfo>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>

static const int AVATAR_DIAMETER (60);
// Highest pixel ratio a decoded avatar image keeps detail for (400% scaling).
static const int MAX_AVATAR_DEVICE_PIXEL_RATIO(4);
static const int AVATAR_LETTER_SIZE_PT_FULL (60);
static const int LETTER_PIXMAP_SIZE (150);
static const int LATO_FONT_ADJUST(-4);

AvatarWidget::AvatarWidget(QWidget* parent) :
    QWidget(parent)
{
}

void AvatarWidget::setUserEmail(const char* userEmail)
{
    mAvatarRequest = UserAttributes::Avatar::requestAvatar(userEmail);
    if(mAvatarRequest)
    {
        mAvatarConnection = connect(mAvatarRequest.get(), &UserAttributes::Avatar::attributeReady, this, [this](){
            emit avatarUpdated();
            update();
        });
    }
}

void AvatarWidget::clearData()
{
    disconnect(mAvatarConnection);
    mAvatarRequest.reset();
}

QSize AvatarWidget::minimumSizeHint() const
{
    return QSize(AVATAR_DIAMETER, AVATAR_DIAMETER);
}

QSize AvatarWidget::sizeHint() const
{
    return QSize(AVATAR_DIAMETER, AVATAR_DIAMETER);
}

void AvatarWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    const qreal dpr = devicePixelRatioF();
    const QPixmap avatarPixmap = (mAvatarRequest && mAvatarRequest->isAttributeReady()) ?
                                     (mAvatarRequest->getPixmap(width(), dpr)) :
                                     (AvatarPixmap::maskFromImagePath(
                                         QString::fromUtf8(UserAttributes::Avatar::DEFAULT_AVATAR),
                                         width(),
                                         dpr));
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    painter.drawPixmap(rect(), avatarPixmap);
}

void AvatarWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        emit clicked();
    }
}

QImage AvatarPixmap::maskedImageFromPath(const QString& pathToFile)
{
    // Return the image loaded from pathToFile masked with a smooth circle.
    // Load image and convert to 32-bit premultiplied ARGB (adds an alpha channel, in the
    // format QPixmap uses, so converting it to a pixmap for each size needs no conversion):
    // Snipped based on Stefan scherfke code
    if (!QFileInfo::exists(pathToFile))
    {
        return QImage();
    }

    QImage out_img;
    QImage image(pathToFile, "jpg");

    if (!image.isNull())
    {
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);

        // Crop image to a square:
        int imgsize = qMin(image.width(), image.height());
        QRect rect = QRect((image.width() - imgsize) / 2,
                           (image.height() - imgsize) / 2,
                           imgsize,
                           imgsize);
        image = image.copy(rect);

        // The result is kept for the avatar's lifetime: keep no more detail than the largest
        // avatar can show (AVATAR_DIAMETER at MAX_AVATAR_DEVICE_PIXEL_RATIO).
        const int maxImgSize = AVATAR_DIAMETER * MAX_AVATAR_DEVICE_PIXEL_RATIO;
        if (imgsize > maxImgSize)
        {
            image =
                image.scaled(maxImgSize, maxImgSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            imgsize = maxImgSize;
        }

        // Create the output image with the same dimensions and an alpha channel
        // and make it completely transparent:
        out_img = QImage(imgsize, imgsize, QImage::Format_ARGB32_Premultiplied);
        out_img.fill(Qt::transparent);

        // Create a texture brush and paint a circle with the original image onto
        // the output image:
        QBrush brush = QBrush(image);                       // Create texture brush
        QPainter painter(&out_img);                         // Paint the output image
        painter.setPen(Qt::NoPen);                          // Don't draw an outline
        painter.setRenderHint(QPainter::Antialiasing, true);// Use AA

        painter.setBrush(brush);                            // Use the image texture brush
        painter.drawEllipse(0, 0, imgsize, imgsize);        // Actually draw the circle

        painter.end();                                      // We are done (segfault if you forget this)
    }

    return out_img;
}

QPixmap AvatarPixmap::toDevicePixmap(const QImage& maskedImage, int size, qreal devicePixelRatio)
{
    if (maskedImage.isNull())
    {
        return QPixmap();
    }

    // Convert the image to a pixmap and rescale it to the target device pixels,
    // so it is drawn 1:1 (sharp) on a display with the given pixel ratio:
    const int deviceSize = qMax(1, qRound(devicePixelRatio * size));
    QPixmap pm = QPixmap::fromImage(maskedImage)
                     .scaled(deviceSize, deviceSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pm.setDevicePixelRatio(devicePixelRatio);

    return pm;
}

QPixmap AvatarPixmap::maskFromImagePath(const QString& pathToFile, int size, qreal devicePixelRatio)
{
    return toDevicePixmap(maskedImageFromPath(pathToFile), size, devicePixelRatio);
}

QPixmap AvatarPixmap::createFromLetter(const QString& letter,
                                       const QColor& primaryColor,
                                       const QColor& secondaryColor,
                                       int size,
                                       qreal devicePixelRatio)
{
    QPixmap pm(QSize(LETTER_PIXMAP_SIZE, LETTER_PIXMAP_SIZE));
    QRect rect = pm.rect();

    // Setup background gradient: primaryColor to secondaryColor, bottom left to top right
    QLinearGradient gradient(rect.bottomLeft(), rect.topRight());
    gradient.setColorAt(1.0, primaryColor);
    gradient.setColorAt(0.0, secondaryColor);

    // Draw background
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing );
    painter.setPen(Qt::NoPen);
    painter.setBrush(QBrush(gradient));
    painter.drawEllipse(rect);

    // Draw letter with drop shadow (using background base color, but darker)
    QFont font = painter.font();
    font.setPointSize(AVATAR_LETTER_SIZE_PT_FULL);
    font.setWeight(QFont::Weight::DemiBold);
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(rect.adjusted(0, LATO_FONT_ADJUST, 0, 0), letter, QTextOption(Qt::AlignCenter));

    painter.end();
    // Rescale to the target device pixels, so it is drawn 1:1 (sharp) on a display
    // with the given pixel ratio:
    const int deviceSize = qMax(1, qRound(devicePixelRatio * size));
    pm = pm.scaled(deviceSize, deviceSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pm.setDevicePixelRatio(devicePixelRatio);

    return pm;
}
