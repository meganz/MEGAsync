#include "TokenParserWidgetManager.h"

#include "DialogOpener.h"
#include "MegaApplication.h"
#include "ThemeManager.h"

#include <QBitmap>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QLineEdit>
#include <QtConcurrent/QtConcurrent>
#include <QToolButton>
#include <QToolTip>
#include <QVariant>

#include <utility>

namespace // anonymous namespace to hide names from other translation units
{
static QRegularExpression
    COLOR_TOKEN_REGULAR_EXPRESSION(QLatin1String("(#.*) *; *\\/\\* *colorToken\\.(.*)\\*\\/"));

static const QString JSON_THEMED_COLOR_TOKEN_FILE =
    QLatin1String(":/colors/ColorThemedTokens.json");
static const QString CSS_STANDARD_WIDGETS_COMPONENTS_FILE =
    QLatin1String(":/style/WidgetsComponentsStyleSheetsTokens.css");

// Dynamic property where each widget keeps its pristine (untouched) stylesheet,
// i.e. the one defined in the .ui before the standard-components block is prepended.
// We must always re-tokenize from this base: widget->styleSheet() returns the live
// sheet, which already contains the prepended standard block, so reading it back as
// input would prepend another copy on every theme change (unbounded growth).
static const char* BASE_STYLESHEET_PROPERTY = "tokenizerBaseStyleSheet";

enum COLOR_TOKEN_CAPTURE_INDEX
{
    COLOR_WHOLE_MATCH,
    COLOR_HEX_COLOR_VALUE,
    COLOR_DESIGN_TOKEN_NAME
};
}

TokenParserWidgetManager::TokenParserWidgetManager(QObject* parent):
    QObject{parent}
{
    connect(ThemeManager::instance(),
            &ThemeManager::themeChanged,
            this,
            &TokenParserWidgetManager::onThemeChanged);
    connect(MegaSyncApp,
            &MegaApplication::updateUserInterface,
            this,
            &TokenParserWidgetManager::onUpdateRequested,
            Qt::QueuedConnection);

    COLOR_TOKEN_REGULAR_EXPRESSION.optimize();

    loadColorThemeJson();
    loadStandardStyleSheetComponents();
    updateToolTipPalette();
}

void TokenParserWidgetManager::loadStandardStyleSheetComponents()
{
    mThemedStandardComponentsStyleSheet.clear();

    QFile file(CSS_STANDARD_WIDGETS_COMPONENTS_FILE);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        qWarning() << __func__ << " Error opening file : " << file.fileName();
        return;
    }

    QByteArray data = file.readAll();
    if (data.isEmpty())
    {
        qWarning() << __func__ << " Error reading file : " << file.fileName();
        return;
    }

    QString sourceStandardComponentsStyleSheet = QString::fromLatin1(data);
    for (const auto& theme: mColorThemedTokens.keys())
    {
        const auto& colorTokens = mColorThemedTokens.value(theme);

        replaceColorTokens(sourceStandardComponentsStyleSheet, colorTokens);
        mThemedStandardComponentsStyleSheet[theme] = sourceStandardComponentsStyleSheet;
    }
}

void TokenParserWidgetManager::loadColorThemeJson()
{
    mColorThemedTokens.clear();

    QFile file(JSON_THEMED_COLOR_TOKEN_FILE);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        qWarning() << __func__ << " Error opening file : " << file.fileName();
        return;
    }

    QByteArray jsonData = file.readAll();
    QJsonDocument jsonDoc = QJsonDocument::fromJson(jsonData);
    if (!jsonDoc.isObject())
    {
        qWarning() << __func__ << " Error invalid json format on file : " << file.fileName();
        return;
    }

    QJsonObject rootObj = jsonDoc.object();
    for (auto it = rootObj.begin(); it != rootObj.end(); ++it)
    {
        QMap<QString, QString> tokens;

        QString theme = it.key();
        QJsonObject token = it.value().toObject();

        for (auto innerIt = token.begin(); innerIt != token.end(); ++innerIt)
        {
            tokens.insert(innerIt.key(), innerIt.value().toString());
        }

        mColorThemedTokens.insert(theme, tokens);
    }
}

void TokenParserWidgetManager::onUpdateRequested()
{
    applyCurrentTheme();
}

// performance mesurament code will be removed in latter stages of project.
void TokenParserWidgetManager::applyCurrentTheme(QWidget* dialog)
{
    if (!dialog)
    {
        return;
    }

#if defined QT_DEBUG
    auto start = std::chrono::steady_clock::now();
#endif
    applyTheme(dialog);

#if defined QT_DEBUG
    auto end = std::chrono::steady_clock::now();
    std::chrono::duration<float> elapsed = end - start;

    qDebug() << "Time used to apply the theme : "
             << std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count() << " µs"
             << "to the following dialog : " << dialog->objectName();
#endif
}

void TokenParserWidgetManager::registerWidgetForTheming(QWidget* dialog)
{
    QObject::connect(dialog,
                     &QWidget::destroyed,
                     this,
                     [this, dialog]()
                     {
                         mRegisteredWidgets.remove(dialog);
                     });
    mRegisteredWidgets.insert(dialog);
    applyCurrentTheme(dialog);
}

void TokenParserWidgetManager::polish(QWidget* widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void TokenParserWidgetManager::applyCurrentTheme()
{
    foreach(const auto& dialog, DialogOpener::getAllOpenedDialogs())
    {
        applyCurrentTheme(dialog);
    }

    for (auto widget: std::as_const(mRegisteredWidgets))
    {
        applyCurrentTheme(widget);
    }
}

QColor TokenParserWidgetManager::getColor(const QString& colorToken)
{
    return getColor(colorToken, ThemeManager::instance()->getSelectedColorSchemaString());
}

QColor TokenParserWidgetManager::getColor(const QString& colorToken, const QString& colorSchema)
{
    QColor color;

    if (!mColorThemedTokens.contains(colorSchema))
    {
        qWarning() << __func__ << " Error theme not found : " << colorSchema;
    }
    else
    {
        const auto& colorTokens = mColorThemedTokens.value(colorSchema);
        color = QColor(colorTokens.value(colorToken, QString()));
        if (!color.isValid())
        {
            mega::MegaApi::log(mega::MegaApi::LOG_LEVEL_ERROR,
                               QString::fromUtf8("Color token not found: %1.")
                                   .arg(colorToken)
                                   .toUtf8()
                                   .constData());
            qWarning() << __func__ << " Error color token not found : " << colorToken;
            Q_ASSERT(false);
        }
    }

    return color;
}

void TokenParserWidgetManager::styleQFileDialog(QPointer<QFileDialog> dialog)
{
    if (dialog)
    {
        const auto dimension = QLatin1String("small");
        auto* buttonBox = dialog->findChild<QDialogButtonBox*>(QLatin1String("buttonBox"));
        if (buttonBox)
        {
            auto applyButtonDesignProperties =
                [&dimension, buttonBox](QLatin1String designTypeValue,
                                        QDialogButtonBox::StandardButton buttonType)
            {
                auto* button = buttonBox->button(buttonType);
                if (button)
                {
                    button->setIcon({});
                    button->setProperty("type", designTypeValue);
                    button->setProperty("dimension", dimension);
                }
            };

            applyButtonDesignProperties(QLatin1String("primary"), QDialogButtonBox::Open);
            applyButtonDesignProperties(QLatin1String("primary"), QDialogButtonBox::Save);
            applyButtonDesignProperties(QLatin1String("secondary"), QDialogButtonBox::Cancel);
        }

        auto applyItemDesignProperties = [&dimension](auto itQWidget)
        {
            itQWidget->setProperty("type", QLatin1String("mega"));
            itQWidget->setProperty("dimension", dimension);
        };

        auto cbs = dialog->findChildren<QComboBox*>();
        std::for_each(cbs.cbegin(), cbs.cend(), applyItemDesignProperties);

        auto les = dialog->findChildren<QLineEdit*>();
        std::for_each(les.cbegin(), les.cend(), applyItemDesignProperties);
    }
}

void TokenParserWidgetManager::applyTheme(QWidget* widget, bool prependStandardComponents)
{
    if (!widget)
    {
        return;
    }

    auto currentTheme = ThemeManager::instance()->getSelectedColorSchemaString();

    QVariant baseStyleSheet = widget->property(BASE_STYLESHEET_PROPERTY);
    QString widgetStyleSheet;
    if (baseStyleSheet.isValid())
    {
        widgetStyleSheet = baseStyleSheet.toString();
    }
    else
    {
        widgetStyleSheet = widget->styleSheet();
        widget->setProperty(BASE_STYLESHEET_PROPERTY, widgetStyleSheet);
    }

    if (!mColorThemedTokens.contains(currentTheme))
    {
        qWarning() << __func__ << " Error theme not found : " << currentTheme;
        return;
    }

    const auto& colorTokens = mColorThemedTokens.value(currentTheme);

    // Skip the expensive regex pass for stylesheets that contain no color
    // tokens — QString::contains is much cheaper than QRegularExpression
    // globalMatch, and many widgets carry rules like "border: none;" with
    // nothing to tokenize.
    if (widgetStyleSheet.contains(QLatin1String("colorToken.")))
    {
        replaceColorTokens(widgetStyleSheet, colorTokens);
    }

    tokenizeChildStyleSheets(widget);
    removeFrameOnDialogCombos(widget);

    // Only the top-level themed widget receives the global standard-components stylesheet.
    // Prepending it onto every child with a local styleSheet would inject rules like
    // QGroupBox[type="mega"] { background-color: transparent; } directly onto the child,
    // overriding ID-specific overrides defined in the parent dialog's stylesheet.
    QString styleSheet = prependStandardComponents ?
                             mThemedStandardComponentsStyleSheet[currentTheme] % widgetStyleSheet :
                             widgetStyleSheet;

    widget->setStyleSheet(styleSheet);
}

void TokenParserWidgetManager::removeFrameOnDialogCombos(QWidget* widget)
{
    auto comboBoxes = widget->findChildren<QComboBox*>();
    if (comboBoxes.isEmpty())
    {
        return;
    }

    for (auto comboBox: std::as_const(comboBoxes))
    {
        comboBox->view()->window()->setWindowFlags(Qt::Popup | Qt::FramelessWindowHint |
                                                   Qt::NoDropShadowWindowHint);
        comboBox->view()->window()->setAttribute(Qt::WA_TranslucentBackground);
    }
}

void TokenParserWidgetManager::replaceColorTokens(QString& styleSheet,
                                                  const ColorTokens& colorTokens)
{
    QRegularExpressionMatchIterator matchIterator =
        COLOR_TOKEN_REGULAR_EXPRESSION.globalMatch(styleSheet);

    QVector<QRegularExpressionMatch> matches;

    // Save in a container to do a reverse iteration later
    while (matchIterator.hasNext())
    {
        QRegularExpressionMatch match = matchIterator.next();
        matches.append(match);
    }

    // If we do a reverse iterator, we don´t affect the previous match with our changes
    for (auto match = matches.rbegin(); match != matches.rend(); ++match)
    {
        if (match->lastCapturedIndex() == COLOR_TOKEN_CAPTURE_INDEX::COLOR_DESIGN_TOKEN_NAME)
        {
            const QString& tokenValue = colorTokens.value(
                match->captured(COLOR_TOKEN_CAPTURE_INDEX::COLOR_DESIGN_TOKEN_NAME));

            auto startIndex =
                match->capturedStart(COLOR_TOKEN_CAPTURE_INDEX::COLOR_HEX_COLOR_VALUE);
            auto endIndex = match->capturedEnd(COLOR_TOKEN_CAPTURE_INDEX::COLOR_HEX_COLOR_VALUE);
            styleSheet.replace(startIndex, endIndex - startIndex, tokenValue);
        }
    }
}

std::shared_ptr<TokenParserWidgetManager> TokenParserWidgetManager::instance()
{
    static std::shared_ptr<TokenParserWidgetManager> manager(new TokenParserWidgetManager());
    return manager;
}

void TokenParserWidgetManager::onThemeChanged()
{
    updateToolTipPalette();
    applyCurrentTheme();
}

void TokenParserWidgetManager::updateToolTipPalette()
{
    // Since Qt6, QStyleSheetStyle no longer lets the stylesheet "color" rule
    // override palette brushes explicitly set by the application (it checks
    // QPalette::isBrushSet), and QTipLabel applies QToolTip::palette() to
    // itself. Keep the tooltip palette in sync with the theme tokens so it
    // matches the QToolTip rule in the standard components stylesheet.
    QPalette palette = QToolTip::palette();
    palette.setColor(QPalette::ToolTipBase, getColor(QLatin1String("background-inverse")));
    palette.setColor(QPalette::ToolTipText, getColor(QLatin1String("text-inverse")));
    QToolTip::setPalette(palette);
}

void TokenParserWidgetManager::tokenizeChildStyleSheets(QWidget* widget)
{
    auto children = widget->findChildren<QWidget*>();
    for (const auto& child: std::as_const(children))
    {
        if (!child->styleSheet().isEmpty())
        {
            applyTheme(child, false);
        }
    }
}
