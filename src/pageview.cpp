// SPDX-License-Identifier: GPL-3.0-or-later
#include "pageview.h"

#include <QPainter>

PageView::PageView(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
}

void PageView::setDocument(Document *document)
{
    if (m_document == document) {
        return;
    }
    if (m_document) {
        m_document->disconnect(this);
    }
    m_document = document;
    if (m_document) {
        connect(m_document, &Document::contentChanged, this, [this] {
            Q_EMIT imageSizeChanged();
            update();
        });
        connect(m_document, &Document::pageEdited, this, [this](int page) {
            if (page == m_page) {
                update();
            }
        });
    }
    Q_EMIT documentChanged();
    Q_EMIT imageSizeChanged();
    update();
}

void PageView::setPage(int page)
{
    if (m_page == page) {
        return;
    }
    m_page = page;
    Q_EMIT pageChanged();
    Q_EMIT imageSizeChanged();
    update();
}

void PageView::setZoom(qreal zoom)
{
    if (qFuzzyCompare(m_zoom, zoom)) {
        return;
    }
    m_zoom = zoom;
    Q_EMIT zoomChanged();
    update();
}

void PageView::setOrigin(const QPointF &origin)
{
    if (m_origin == origin) {
        return;
    }
    m_origin = origin;
    Q_EMIT originChanged();
    update();
}

QSize PageView::imageSize() const
{
    return m_document ? m_document->pageSize(m_page) : QSize();
}

void PageView::paint(QPainter *painter)
{
    if (!m_document || m_zoom <= 0) {
        return;
    }
    const QImage image = m_document->composed(m_page);
    if (image.isNull()) {
        return;
    }
    const QRectF pageRect(m_origin, QSizeF(image.size()) * m_zoom);
    const QRectF target = pageRect.intersected(boundingRect());
    if (target.isEmpty()) {
        return;
    }
    const QRectF source((target.topLeft() - m_origin) / m_zoom, target.size() / m_zoom);
    // Smooth when shrinking or slightly enlarging; crisp pixels when zoomed far in,
    // so it is obvious exactly which pixels a bar covers
    painter->setRenderHint(QPainter::SmoothPixmapTransform, m_zoom < 3.0);
    painter->drawImage(target, image, source);
}
