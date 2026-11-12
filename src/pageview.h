// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPointer>
#include <QQuickPaintedItem>

#include "document.h"

/**
 * Paints the visible part of one document page.
 *
 * The item stays the size of the viewport; scrolling and zooming move the
 * page underneath it, so even a huge scan never needs a huge texture.
 */
class PageView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(Document *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY pageChanged)
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    /// Where the top-left corner of the page sits, in item coordinates
    Q_PROPERTY(QPointF origin READ origin WRITE setOrigin NOTIFY originChanged)
    /// Size of the shown page in image pixels
    Q_PROPERTY(QSize imageSize READ imageSize NOTIFY imageSizeChanged)

public:
    explicit PageView(QQuickItem *parent = nullptr);

    Document *document() const { return m_document; }
    void setDocument(Document *document);
    int page() const { return m_page; }
    void setPage(int page);
    qreal zoom() const { return m_zoom; }
    void setZoom(qreal zoom);
    QPointF origin() const { return m_origin; }
    void setOrigin(const QPointF &origin);
    QSize imageSize() const;

    void paint(QPainter *painter) override;

Q_SIGNALS:
    void documentChanged();
    void pageChanged();
    void zoomChanged();
    void originChanged();
    void imageSizeChanged();

private:
    QPointer<Document> m_document;
    int m_page = 0;
    qreal m_zoom = 1.0;
    QPointF m_origin;
};
