import QtQuick

Text {
    color: Theme.text
    textFormat: Text.PlainText
    font.features: Theme.numericFontFeatures
    font.pixelSize: 13
    elide: Text.ElideRight
    verticalAlignment: Text.AlignVCenter
    renderType: Text.NativeRendering
}
