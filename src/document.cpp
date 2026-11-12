// SPDX-License-Identifier: GPL-3.0-or-later
#include "document.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <KLocalizedString>

using namespace Qt::StringLiterals;

namespace
{
// Resolution PDF pages are turned into pictures at. High enough to keep small
// print readable, low enough to keep long documents manageable.
constexpr int PdfDpi = 200;
constexpr int ScreenDpi = 96;
}

Document::Document(QObject *parent)
    : QObject(parent)
{
}

Document::~Document()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(1000);
    }
}

void Document::setBusy(const QString &text, int done, int total)
{
    m_busyText = text;
    m_busyDone = done;
    m_busyTotal = total;
    Q_EMIT busyChanged();
}

void Document::setContent(QList<Page> pages, const QUrl &source, const QString &fileName, bool isPdf, std::unique_ptr<QTemporaryDir> dir)
{
    m_pages = std::move(pages);
    m_dir = std::move(dir);
    m_source = source;
    m_fileName = fileName;
    m_isPdf = isPdf;
    m_ops.clear();
    m_redo.clear();
    m_modified = false;
    m_cachePage = -1;
    m_cache = QImage();
    Q_EMIT contentChanged();
    Q_EMIT historyChanged();
    Q_EMIT pageEdited(0);
}

void Document::open(const QUrl &url)
{
    if (busy()) {
        return;
    }
    if (!url.isLocalFile()) {
        Q_EMIT failed(i18n("Only files stored on this system can be opened. Download the file first, then open it again."));
        return;
    }
    const QString path = url.toLocalFile();
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable()) {
        Q_EMIT failed(i18n("“%1” could not be read. Check that the file still exists and that it may be opened.", info.fileName()));
        return;
    }

    if (QMimeDatabase().mimeTypeForFile(path).inherits(u"application/pdf"_s)) {
        openPdf(path);
        return;
    }

    QImageReader reader(path);
    reader.setAutoTransform(true); // honour the rotation stored by cameras
    reader.setDecideFormatFromContent(true);
    const QImage image = reader.read();
    if (image.isNull()) {
        Q_EMIT failed(i18n("“%1” is not an image or PDF document that can be opened here.", info.fileName()));
        return;
    }
    setContent({Page{image, QString(), image.size()}}, url, info.fileName(), false, nullptr);
}

void Document::openPdf(const QString &path)
{
    m_pendingDir = std::make_unique<QTemporaryDir>();
    if (!m_pendingDir->isValid()) {
        m_pendingDir.reset();
        Q_EMIT failed(i18n("There is no room for temporary files. Free some disk space and try again."));
        return;
    }

    setBusy(i18n("Opening document…"));
    m_process = new QProcess(this);
    m_process->setProgram(u"pdftoppm"_s);
    m_process->setArguments({u"-png"_s, u"-r"_s, QString::number(PdfDpi), u"-progress"_s, path, m_pendingDir->filePath(u"page"_s)});
    m_process->setProcessChannelMode(QProcess::SeparateChannels);

    // With -progress, pdftoppm reports "<page> <last page> <file>" for every finished page
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        const QList<QByteArray> lines = m_process->readAllStandardError().split('\n');
        for (const QByteArray &line : lines) {
            const QList<QByteArray> parts = line.split(' ');
            if (parts.size() >= 3) {
                bool okDone = false, okTotal = false;
                const int done = parts[0].toInt(&okDone);
                const int total = parts[1].toInt(&okTotal);
                if (okDone && okTotal && total > 0) {
                    setBusy(m_busyText, done, total);
                }
            }
        }
    });
    connect(m_process, &QProcess::errorOccurred, this, [this, path](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            pdfRendered(path, false);
        }
    });
    connect(m_process, &QProcess::finished, this, [this, path](int exitCode, QProcess::ExitStatus status) {
        pdfRendered(path, status == QProcess::NormalExit && exitCode == 0);
    });
    m_process->start();
}

void Document::pdfRendered(const QString &path, bool ok)
{
    const bool missingTool = m_process->error() == QProcess::FailedToStart;
    m_process->deleteLater();
    m_process = nullptr;
    const QString name = QFileInfo(path).fileName();

    QList<Page> pages;
    if (ok) {
        const QDir dir(m_pendingDir->path());
        // pdftoppm pads the page numbers, so sorting by name is sorting by page
        const QStringList files = dir.entryList({u"page-*.png"_s}, QDir::Files, QDir::Name);
        for (const QString &file : files) {
            const QString full = dir.filePath(file);
            const QSize size = QImageReader(full).size();
            if (size.isValid()) {
                pages.append(Page{QImage(), full, size});
            }
        }
    }

    setBusy(QString());
    if (pages.isEmpty()) {
        m_pendingDir.reset();
        if (missingTool) {
            Q_EMIT failed(i18n("PDF documents need the “pdftoppm” tool, which is not installed. Install the poppler-tools package (poppler-utils on some systems) and open the document again."));
        } else {
            Q_EMIT failed(i18n("“%1” could not be opened. The document may be damaged or protected by a password.", name));
        }
        return;
    }
    setContent(std::move(pages), QUrl::fromLocalFile(path), name, true, std::move(m_pendingDir));
}

bool Document::clipboardHasImage() const
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    return mime && (mime->hasImage() || mime->hasUrls());
}

void Document::openClipboard()
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (mime && mime->hasImage()) {
        const QImage image = QGuiApplication::clipboard()->image();
        if (!image.isNull()) {
            setContent({Page{image, QString(), image.size()}}, QUrl(), i18nc("Name of a picture pasted from the clipboard", "Pasted image"), false, nullptr);
            return;
        }
    }
    if (mime && mime->hasUrls() && !mime->urls().isEmpty()) {
        open(mime->urls().constFirst()); // a file copied in the file manager
        return;
    }
    Q_EMIT failed(i18n("The clipboard does not contain an image. Copy an image or a screenshot, then paste again."));
}

void Document::copyToClipboard(int page)
{
    if (page >= 0 && page < m_pages.size()) {
        QGuiApplication::clipboard()->setImage(composed(page));
    }
}

QSize Document::pageSize(int page) const
{
    return page >= 0 && page < m_pages.size() ? m_pages[page].size : QSize();
}

void Document::addOperation(int page, const QRectF &rect, Tool tool)
{
    if (page < 0 || page >= m_pages.size() || busy()) {
        return;
    }
    const QRect area = rect.normalized().toAlignedRect().intersected(QRect(QPoint(0, 0), m_pages[page].size));
    if (area.width() < 2 || area.height() < 2) {
        return; // a stray click, not a drag
    }
    const Operation op{page, area, tool};
    if (m_cachePage == page) {
        apply(m_cache, op);
    }
    m_ops.append(op);
    m_redo.clear();
    m_modified = true;
    Q_EMIT historyChanged();
    Q_EMIT pageEdited(page);
}

void Document::undo()
{
    if (m_ops.isEmpty() || busy()) {
        return;
    }
    const Operation op = m_ops.takeLast();
    m_redo.append(op);
    m_cachePage = -1; // rebuilt from the original on the next paint
    m_modified = true;
    Q_EMIT historyChanged();
    Q_EMIT pageEdited(op.page);
}

void Document::redo()
{
    if (m_redo.isEmpty() || busy()) {
        return;
    }
    const Operation op = m_redo.takeLast();
    if (m_cachePage == op.page) {
        apply(m_cache, op);
    }
    m_ops.append(op);
    m_modified = true;
    Q_EMIT historyChanged();
    Q_EMIT pageEdited(op.page);
}

void Document::apply(QImage &image, const Operation &op)
{
    QPainter painter(&image);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    if (op.tool == Fill) {
        painter.fillRect(op.rect, Qt::black);
        return;
    }

    // Blur by throwing the detail away: shrink the area until a line of text
    // is one or two pixels tall, then stretch it back. Unlike a soft-focus
    // filter this cannot be sharpened back into something readable.
    const int shortSide = qMin(op.rect.width(), op.rect.height());
    const int factor = qBound(12, shortSide / 3, 48);
    const QSize small(qMax(1, op.rect.width() / factor), qMax(1, op.rect.height() / factor));
    const QImage blurred = image.copy(op.rect)
                               .scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                               .scaled(op.rect.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    painter.drawImage(op.rect.topLeft(), blurred);
}

QImage Document::render(int page) const
{
    const Page &source = m_pages[page];
    QImage image = source.image.isNull() ? QImage(source.file) : source.image;
    image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    for (const Operation &op : m_ops) {
        if (op.page == page) {
            apply(image, op);
        }
    }
    return image;
}

QImage Document::composed(int page)
{
    if (page < 0 || page >= m_pages.size()) {
        return QImage();
    }
    if (m_cachePage != page) {
        m_cache = render(page);
        m_cachePage = page;
    }
    return m_cache;
}

QUrl Document::suggestedSaveUrl() const
{
    QString folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    QString base = i18nc("File name for a pasted picture, without extension", "pasted-image");
    QString suffix = u"png"_s;
    if (m_source.isLocalFile()) {
        const QFileInfo info(m_source.toLocalFile());
        folder = info.absolutePath();
        base = info.completeBaseName();
        const QString original = info.suffix().toLower();
        if (m_isPdf) {
            suffix = u"pdf"_s;
        } else if (QImageWriter::supportedImageFormats().contains(original.toLatin1())) {
            suffix = original;
        }
    }
    const QString name = i18nc("File name suggested for the censored copy: %1 is the original name, %2 the extension", "%1-censored.%2", base, suffix);
    return QUrl::fromLocalFile(QDir(folder).filePath(name));
}

void Document::save(const QUrl &url, int currentPage)
{
    if (!loaded() || busy()) {
        return;
    }
    if (!url.isLocalFile()) {
        Q_EMIT failed(i18n("The file can only be saved on this system. Choose a local folder."));
        return;
    }
    QString path = url.toLocalFile();
    QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix.isEmpty()) {
        suffix = m_isPdf ? u"pdf"_s : u"png"_s;
        path += u'.' + suffix;
    }

    m_saveFile = std::make_unique<QSaveFile>(path);
    if (!m_saveFile->open(QIODevice::WriteOnly)) {
        m_saveFile.reset();
        Q_EMIT failed(i18n("“%1” could not be written. Choose a folder where files may be saved.", QFileInfo(path).fileName()));
        return;
    }

    if (suffix == "pdf"_L1) {
        // One page per turn of the event loop, so the window stays responsive
        m_pdf = std::make_unique<QPdfWriter>(m_saveFile.get());
        m_pdf->setCreator(u"Obfuskate"_s);
        m_savePage = 0;
        setBusy(i18n("Saving document…"), 0, m_pages.size());
        QTimer::singleShot(0, this, &Document::savePdfStep);
        return;
    }

    QImage image = render(qBound(0, currentPage, m_pages.size() - 1));
    if (suffix == "jpg"_L1 || suffix == "jpeg"_L1 || suffix == "bmp"_L1) {
        // No transparency in these formats; put the picture on white like viewers do
        QImage flat(image.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter(&flat).drawImage(0, 0, image);
        image = flat;
    }
    QImageWriter writer(m_saveFile.get(), suffix.toLatin1());
    if (suffix == "jpg"_L1 || suffix == "jpeg"_L1 || suffix == "webp"_L1) {
        writer.setQuality(92);
    }
    if (!writer.canWrite()) {
        m_saveFile->cancelWriting();
        m_saveFile.reset();
        Q_EMIT failed(i18n("Files ending in “.%1” cannot be written. Use a name ending in .png, .jpg, .webp, or .pdf.", suffix));
        return;
    }
    finishSave(writer.write(image));
}

void Document::savePdfStep()
{
    const int page = m_savePage;
    const QImage image = render(page).convertToFormat(QImage::Format_RGB32);
    const qreal dpi = m_isPdf ? PdfDpi : ScreenDpi;
    const QSizeF points(image.width() * 72.0 / dpi, image.height() * 72.0 / dpi);
    // Each page keeps its own size; a wide page is described as a tall sheet turned on its side
    const bool wide = points.width() > points.height();
    const QPageSize sheet(wide ? points.transposed() : points, QPageSize::Point, QString(), QPageSize::ExactMatch);
    m_pdf->setPageLayout(QPageLayout(sheet, wide ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF(0, 0, 0, 0), QPageLayout::Point, QMarginsF(0, 0, 0, 0)));

    bool ok = true;
    if (page == 0) {
        m_pdf->setResolution(qRound(dpi));
        m_pdfPainter = std::make_unique<QPainter>();
        ok = m_pdfPainter->begin(m_pdf.get());
    } else {
        ok = m_pdf->newPage();
    }
    if (ok) {
        m_pdfPainter->drawImage(QRectF(0, 0, m_pdf->width(), m_pdf->height()), image);
    }

    ++m_savePage;
    if (!ok || m_savePage >= m_pages.size()) {
        if (m_pdfPainter->isActive()) {
            m_pdfPainter->end();
        }
        m_pdfPainter.reset();
        m_pdf.reset();
        setBusy(QString());
        finishSave(ok);
        return;
    }
    setBusy(m_busyText, m_savePage, m_pages.size());
    QTimer::singleShot(0, this, &Document::savePdfStep);
}

void Document::finishSave(bool ok)
{
    const QString name = QFileInfo(m_saveFile->fileName()).fileName();
    if (ok) {
        ok = m_saveFile->commit();
    } else {
        m_saveFile->cancelWriting();
    }
    m_saveFile.reset();
    if (!ok) {
        Q_EMIT failed(i18n("“%1” could not be saved. Check that there is enough free space and that the folder may be written to.", name));
        return;
    }
    m_modified = false;
    Q_EMIT historyChanged();
    Q_EMIT saved(name);
}
