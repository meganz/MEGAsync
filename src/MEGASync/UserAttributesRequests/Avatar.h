#ifndef AVATARATTRIBUTESREQUESTS_H
#define AVATARATTRIBUTESREQUESTS_H

#include "UserAttributesManager.h"

#include <QColor>
#include <QIcon>
#include <QImage>
#include <QPixmap>

#include <optional>

namespace UserAttributes
{

class FullName;

class Avatar : public AttributeRequest
{
    Q_OBJECT

public:

    Avatar(const QString& userEmail);

    static std::shared_ptr<const Avatar> requestAvatar(const char* user_email = nullptr);

    void onRequestFinish(mega::MegaApi *, mega::MegaRequest *incoming_request, mega::MegaError *e) override;
    void requestAttribute() override;
    RequestInfo fillRequestInfo() override;

    // Returns the avatar as a size x size (logical pixels) pixmap rendered for devicePixelRatio.
    const QPixmap& getPixmap(int size, qreal devicePixelRatio) const;
    // Returns the avatar as an icon holding one pixmap per screen pixel ratio, so QIcon
    // paints the one matching the target screen 1:1.
    QIcon getIcon(int size) const;

    bool isAttributeReady() const override;
    static constexpr char DEFAULT_AVATAR[] = ":/images/default-avatar.jpg";
signals:
    void attributeReady();

private slots:
    void onFullNameAttributeReady();

private:
    struct LetterInfo
    {
        QString symbol;
        QColor primaryColor;
        QColor secondaryColor;
        bool colorNeedsRefresh;

        bool isEmpty() const {return symbol.isNull();}
        void clear()
        {
            symbol.clear();
            primaryColor = QColor();
            secondaryColor = QColor();
            colorNeedsRefresh = true;
        }
    };

    void fillLetterInfo();
    void getLetterColor();

    bool isFileValid(const QString& filePath);
    // Returns mIconPath decoded and masked, or a null image if it can't be decoded.
    const QImage& getMaskedImage() const;
    // Drops the decoded image and the rendered pixmaps, so they are rebuilt on next use.
    void clearRenderedImages();

    // Rendered pixmaps, by logical size and device pixel ratio.
    mutable QMap<QPair<int, qreal>, QPixmap> mIcon;
    // mIconPath decoded once and masked (see AvatarPixmap::maskedImageFromPath()).
    mutable QImage mMaskedImage;
    mutable bool mMaskedImageLoaded = false;
    // Hash of the last undecodable file that was requested again, so each file (by content)
    // is retried only once: a re-download with the same content is not retried, a new one is.
    mutable std::optional<QString> mRetriedInvalidImageHash;
    QString mIconPath;
    LetterInfo mLetterAvatarInfo;
    std::shared_ptr<const FullName> mFullName;
    bool mUseImgFile;
};
}

#endif // USERATTRIBUTESREQUESTS_H
