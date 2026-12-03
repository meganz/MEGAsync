import QtQuick
// NOTE: private Qt module (no API-stability guarantee), used for ColorImage: CPU-side icon
// tinting with no per-frame GPU cost. Smoke-test on every Qt upgrade; public fallback:
// Image + MultiEffect { colorization: 1.0 } (costs one FBO + shader pass per tinted icon).
import QtQuick.Controls.impl

Item {
    id: root

    property alias color: image.color
    property alias source: image.source
    property alias sourceSize: image.sourceSize

    width: image.width
    height: image.height

    ColorImage {
        id: image

        anchors.centerIn: parent
    }
}
