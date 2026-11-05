#ifndef QML_MODULE_TYPE_H
#define QML_MODULE_TYPE_H

#include <QString>
#include <QUrl>

// Identifies a QML type by its module URI and type name, as used by the modern
// Qt QML module API (qt_add_qml_module). Passed to QQmlComponent::loadFromModule.
struct QmlModuleType
{
    QString uri;
    QString type;
};

// Resource URL of a module type embedded by qt_add_qml_module. The modules use
// the standard /qt/qml resource prefix (QTP0001), so type Foo of module a.b is
// embedded at qrc:/qt/qml/a/b/Foo.qml. Needed for QQuickWidget, which (unlike
// QQmlComponent/QQuickView) has no loadFromModule overload and must be given a
// URL via setSource().
inline QUrl qmlModuleTypeUrl(const QmlModuleType& moduleType)
{
    QString path = moduleType.uri;
    path.replace(QLatin1Char('.'), QLatin1Char('/'));
    return QUrl(QStringLiteral("qrc:/qt/qml/%1/%2.qml").arg(path, moduleType.type));
}

#endif // QML_MODULE_TYPE_H
