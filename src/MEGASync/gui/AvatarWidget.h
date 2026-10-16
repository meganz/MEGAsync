#ifndef AVATARWIDGET_H
#define AVATARWIDGET_H

#include <QImage>
#include <QWidget>

#include <memory>

namespace UserAttributes{
   class Avatar;
}

class AvatarWidget : public QWidget
{
    Q_OBJECT

public:
    explicit AvatarWidget(QWidget* parent = 0);

    void setUserEmail(const char *userEmail = nullptr);
    void clearData();

    QSize minimumSizeHint() const;
    QSize sizeHint() const;

signals:
    void avatarUpdated();
    void clicked();

protected:
    void paintEvent(QPaintEvent* event);
    void mousePressEvent(QMouseEvent* event);

private:
    std::shared_ptr<const UserAttributes::Avatar> mAvatarRequest;
    QMetaObject::Connection mAvatarConnection;
};

class AvatarPixmap
{
public:
    // Decodes pathToFile, crops it to a centred square and masks it with a smooth circle, at the
    // file's own resolution capped to what the largest avatar can show. Returns a null image if
    // the file is missing or can't be decoded.
    static QImage maskedImageFromPath(const QString& pathToFile);
    // Scales a masked image to size x size logical pixels, rendered for devicePixelRatio.
    static QPixmap toDevicePixmap(const QImage& maskedImage, int size, qreal devicePixelRatio);
    // The returned pixmap is size x size logical pixels, rendered for devicePixelRatio.
    static QPixmap maskFromImagePath(const QString& pathToFile, int size, qreal devicePixelRatio);
    static QPixmap createFromLetter(const QString& letter,
                                    const QColor& primaryColor,
                                    const QColor& secondaryColor,
                                    int size,
                                    qreal devicePixelRatio);
};

#endif // AVATARWIDGET_H
