/**
 * @file textobject.cpp
 * @brief 揃え・設定サイズと字形キャッシュに基づく形状、検証、状態複製を実装する。
 */
#include "textobject.h"

#include <cmath>

/// @copydoc TextObject::TextObject
TextObject::TextObject(const ShapeData &data)
    : CadObject(data), m_geometry(std::get<TextGeometry>(data.geometryMm))
{
}

/// @copydoc CadObject::localPath
QPainterPath TextObject::localPath(double textModelScale) const
{
    return glyphTransform(textModelScale).map(m_geometry.unitPath);
}

/// @copydoc CadObject::hasValidGeometry
bool TextObject::hasValidGeometry(double textModelScale) const
{
    if (!validTextAlignment(m_geometry.horizontalAlignment, m_geometry.verticalAlignment)
        || m_geometry.text.trimmed().isEmpty() || m_geometry.fontFamily.isEmpty()
        || !std::isfinite(m_geometry.pointSizePt) || m_geometry.pointSizePt <= 0
        || !std::isfinite(textModelScale) || textModelScale <= 0 || !ShapeData::validPoint(m_geometry.anchorMm)
        || m_geometry.unitPath.isEmpty() || !m_geometry.unitBounds.isValid()) {
        return false;
    }
    // index: 字形の座標が有限かを検証するパス要素番号。
    for (int index = 0; index < m_geometry.unitPath.elementCount(); ++index) {
        // element: 1emへ正規化された字形の座標。
        const auto element = m_geometry.unitPath.elementAt(index);
        if (!std::isfinite(element.x) || !std::isfinite(element.y)) {
            return false;
        }
    }
    return m_geometry.unitBounds.contains(m_geometry.unitPath.boundingRect());
}

/// @copydoc CadObject::clone
std::unique_ptr<CadObject> TextObject::clone() const
{
    return std::make_unique<TextObject>(*this);
}

/// @copydoc CadObject::snapshot
ShapeData TextObject::snapshot() const
{
    return makeSnapshot(m_geometry);
}

/// @copydoc TextObject::glyphTransform
QTransform TextObject::glyphTransform(double textModelScale) const
{
    // emMm: 設定ptから換算した1emの実寸mm。
    const double emMm = m_geometry.pointSizePt * (25.4 / 72.0) * textModelScale;
    // transform: 文字の基準点を固定して字形と行ボックスを同じ比率で変換する。
    QTransform transform;
    transform.translate(m_geometry.anchorMm.x(), m_geometry.anchorMm.y());
    transform.scale(emMm, emMm);
    return transform;
}

/// @copydoc TextObject::boundingRect
QRectF TextObject::boundingRect(double textModelScale) const
{
    return glyphTransform(textModelScale).mapRect(m_geometry.unitBounds).translated(position());
}

/// @copydoc TextObject::scalePointSize
void TextObject::scalePointSize(double ratio)
{
    m_geometry.pointSizePt *= ratio;
}
