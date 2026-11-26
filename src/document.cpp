// SPDX-License-Identifier: GPL-3.0-or-later
#include "document.h"

#include <QBuffer>
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QThread>
#include <QTimer>
#include <QXmlStreamReader>

#include <algorithm>

#include <KLocalizedString>

using namespace Qt::StringLiterals;

namespace
{
// Resolution PDF pages are turned into pictures at. High enough to keep small
// print readable, low enough to keep long documents manageable.
constexpr int PdfDpi = 200;
constexpr int ScreenDpi = 96;

// Pages are read by several tesseract processes at once, each kept to one
// thread: that is quicker than fewer processes with several threads each.
constexpr int MaxRecognitionJobs = 8;

// The name tesseract knows a language by. Mostly that is the three-letter
// code, with a few exceptions.
QString recognitionLanguage(const QLocale &locale)
{
    switch (locale.language()) {
    case QLocale::Chinese:
        return locale.script() == QLocale::TraditionalHanScript ? u"chi_tra"_s : u"chi_sim"_s;
    case QLocale::NorwegianBokmal:
    case QLocale::NorwegianNynorsk:
        return u"nor"_s;
    default:
        break;
    }
    const QString code = QLocale::languageToCode(locale.language(), QLocale::ISO639Part2T);
    return code.isEmpty() ? QLocale::languageToCode(locale.language(), QLocale::ISO639Part3) : code;
}

// The numbers of one property in the title of an hOCR element, which looks
// like "bbox 161 126 726 188; baseline 0.002 -14; x_size 62"
QList<qreal> hocrProperty(QStringView title, QLatin1StringView name)
{
    const QList<QStringView> parts = title.split(u';');
    for (QStringView part : parts) {
        part = part.trimmed();
        if (part.size() <= name.size() || !part.startsWith(name) || part[name.size()] != u' ') {
            continue;
        }
        QList<qreal> numbers;
        const QList<QStringView> values = part.mid(name.size()).split(u' ', Qt::SkipEmptyParts);
        for (const QStringView value : values) {
            numbers.append(value.toDouble());
        }
        return numbers;
    }
    return {};
}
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
    stopRecognition();
}

void Document::setBusy(const QString &text, int done, int total)
{
    m_busyText = text;
    m_busyDone = done;
    m_busyTotal = total;
    Q_EMIT busyChanged();
}

void Document::setContent(QList<Page> pages, const QUrl &source, const QString &fileName, bool isPdf, std::unique_ptr<QTemporaryDir> dir, Metadata metadata)
{
    m_pages = std::move(pages);
    m_dir = std::move(dir);
    m_source = source;
    m_fileName = fileName;
    m_isPdf = isPdf;
    m_ops.clear();
    m_redo.clear();
    m_metadata = std::move(metadata);
    m_modified = false;
    m_cachePage = -1;
    m_cache = QImage();
    Q_EMIT contentChanged();
    Q_EMIT metadataChanged();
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
    QImage image = reader.read();
    if (image.isNull()) {
        Q_EMIT failed(i18n("“%1” is not an image or PDF document that can be opened here.", info.fileName()));
        return;
    }
    Metadata metadata;
    metadata.readPicture(path, image);
    setContent({Page{image, QString(), image.size()}}, url, info.fileName(), false, nullptr, std::move(metadata));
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
    Metadata metadata;
    metadata.readPdf(path);
    setContent(std::move(pages), QUrl::fromLocalFile(path), name, true, std::move(m_pendingDir), std::move(metadata));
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
        QImage image = QGuiApplication::clipboard()->image();
        if (!image.isNull()) {
            Metadata metadata;
            metadata.readPicture(QString(), image);
            setContent({Page{image, QString(), image.size()}}, QUrl(), i18nc("Name of a picture pasted from the clipboard", "Pasted image"), false, nullptr, std::move(metadata));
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

QVariantList Document::metadata() const
{
    QVariantList list;
    for (const Metadata::Entry &entry : m_metadata.entries()) {
        list.append(QVariantMap{
            {u"group"_s, entry.group},
            {u"label"_s, entry.label},
            {u"value"_s, entry.value},
            {u"editable"_s, entry.editable},
            {u"kept"_s, entry.kept},
        });
    }
    return list;
}

void Document::setMetadata(const QVariantList &entries)
{
    if (busy() || entries.size() != m_metadata.entries().size()) {
        return;
    }
    bool changed = false;
    for (int index = 0; index < entries.size(); ++index) {
        const QVariantMap entry = entries[index].toMap();
        changed = m_metadata.set(index, entry.value(u"kept"_s).toBool(), entry.value(u"value"_s).toString()) || changed;
    }
    if (changed) {
        m_modified = true;
        Q_EMIT metadataChanged();
        Q_EMIT historyChanged();
    }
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

bool Document::savesAsPdf(const QUrl &url) const
{
    const QString suffix = QFileInfo(url.toLocalFile()).suffix().toLower();
    return suffix == "pdf"_L1 || (suffix.isEmpty() && m_isPdf);
}

void Document::save(const QUrl &url, int currentPage, bool searchable)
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

    searchable = searchable && suffix == "pdf"_L1;
    if (searchable) {
        const QString problem = findRecognitionLanguages();
        if (!problem.isEmpty()) {
            Q_EMIT failed(problem);
            return;
        }
    }

    m_saveFile = std::make_unique<QSaveFile>(path);
    if (!m_saveFile->open(QIODevice::WriteOnly)) {
        m_saveFile.reset();
        Q_EMIT failed(i18n("“%1” could not be written. Choose a folder where files may be saved.", QFileInfo(path).fileName()));
        return;
    }

    if (suffix == "pdf"_L1) {
        m_words.clear();
        if (searchable) {
            startRecognition(); // goes on to startPdf() once every page is read
        } else {
            startPdf();
        }
        return;
    }

    // Qt copies the text a picture file carries into the file it writes; none of that here
    QImage image = Metadata::withoutText(render(qBound(0, currentPage, m_pages.size() - 1)));
    if (suffix == "jpg"_L1 || suffix == "jpeg"_L1 || suffix == "bmp"_L1) {
        // No transparency in these formats; put the picture on white like viewers do
        QImage flat(image.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter(&flat).drawImage(0, 0, image);
        image = flat;
    }
    // Written to memory first: the metadata that is kept goes into the finished file
    QByteArray file;
    QBuffer buffer(&file);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, suffix.toLatin1());
    if (suffix == "jpg"_L1 || suffix == "jpeg"_L1 || suffix == "webp"_L1) {
        writer.setQuality(92);
    }
    if (!writer.canWrite()) {
        m_saveFile->cancelWriting();
        m_saveFile.reset();
        Q_EMIT failed(i18n("Files ending in “.%1” cannot be written. Use a name ending in .png, .jpg, .webp, or .pdf.", suffix));
        return;
    }
    if (!m_isPdf) {
        const QMap<QString, QString> text = m_metadata.pictureText();
        for (auto entry = text.cbegin(); entry != text.cend(); ++entry) {
            image.setText(entry.key(), entry.value());
        }
    }
    bool ok = writer.write(image);
    buffer.close();
    if (ok && !m_isPdf && !m_metadata.writeToPicture(file, suffix)) {
        const QString name = QFileInfo(path).fileName();
        m_saveFile->cancelWriting();
        m_saveFile.reset();
        Q_EMIT busyChanged(); // no longer saving
        Q_EMIT failed(i18n("The metadata that is to be kept could not be written into “%1”, so the file was not saved. Keep fewer entries under Metadata, or use a name ending in .png or .jpg.", name));
        return;
    }
    ok = ok && m_saveFile->write(file) == file.size();
    finishSave(ok);
}

bool Document::textRecognitionAvailable()
{
    return findRecognitionLanguages().isEmpty();
}

// Fills m_languages. Returns what is missing, in words for the user, or nothing when text can be read.
QString Document::findRecognitionLanguages()
{
    m_languages.clear();

    QProcess list;
    list.setProcessChannelMode(QProcess::MergedChannels);
    list.start(u"tesseract"_s, {u"--list-langs"_s});
    if (!list.waitForStarted(5000)) {
        return i18n("Reading the text of a PDF document needs the “tesseract” tool, which is not installed. Install the tesseract-ocr package, or save the document as pictures.");
    }
    list.waitForFinished(5000);

    // One name per line after a heading. "osd" and "equ" are not languages:
    // they find out which way up a page is, and read formulas.
    static const QRegularExpression name(u"^[A-Za-z0-9_/-]+$"_s);
    QStringList installed;
    const QStringList lines = QString::fromUtf8(list.readAll()).split(u'\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QString language = line.trimmed();
        if (name.match(language).hasMatch() && language != "osd"_L1 && language != "equ"_L1) {
            installed.append(language);
        }
    }
    if (installed.isEmpty()) {
        return i18n("Reading the text of a PDF document needs language data for the “tesseract” tool, and none is installed. Install a language package for Tesseract, or save the document as pictures.");
    }

    // The languages of the interface, then English: what most documents are in.
    // Every language added makes reading slower, so not simply all of them.
    // A language is listed from its most to its least exact form ("zh-Hant-TW",
    // "zh-TW", "zh"); only the first says which way of writing is meant.
    const QStringList preferred = QLocale().uiLanguages();
    QList<QLocale::Language> seen;
    for (const QString &tag : preferred) {
        const QLocale locale(tag);
        if (seen.contains(locale.language())) {
            continue;
        }
        seen.append(locale.language());
        const QString language = recognitionLanguage(locale);
        if (installed.contains(language) && !m_languages.contains(language)) {
            m_languages.append(language);
        }
    }
    if (installed.contains(u"eng"_s) && !m_languages.contains(u"eng"_s)) {
        m_languages.append(u"eng"_s);
    }
    if (m_languages.isEmpty()) {
        m_languages.append(installed.constFirst());
    }
    return QString();
}

void Document::startRecognition()
{
    m_words = QList<QList<Word>>(m_pages.size());
    m_nextJobPage = 0;
    m_pagesRead = 0;
    setBusy(i18n("Reading text…"), 0, m_pages.size());
    QTimer::singleShot(0, this, &Document::startRecognitionJob);
}

void Document::startRecognitionJob()
{
    const int limit = qBound(1, QThread::idealThreadCount(), MaxRecognitionJobs);
    if (m_nextJobPage >= m_pages.size() || m_jobs.size() >= limit) {
        return;
    }
    const int page = m_nextJobPage++;

    // What is read is the censored page, never the original. On top of that
    // the censored areas are cleared: a bar next to a word would be taken for
    // part of it, and a blurred area read as nonsense.
    QImage image = render(page).convertToFormat(QImage::Format_RGB32);
    {
        QPainter painter(&image);
        for (const Operation &op : m_ops) {
            if (op.page == page) {
                painter.fillRect(op.rect, Qt::white);
            }
        }
    }
    QByteArray picture;
    QBuffer buffer(&picture);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG", 60); // lightly compressed: it only travels through a pipe

    auto *job = new QProcess(this);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(u"OMP_THREAD_LIMIT"_s, u"1"_s);
    job->setProcessEnvironment(environment);
    job->setProgram(u"tesseract"_s);
    QStringList arguments{u"stdin"_s, u"stdout"_s, u"-l"_s, m_languages.join(u'+')};
    if (m_isPdf) {
        // Known here. For an image, tesseract goes by what the file says or by the size of the letters.
        arguments << u"--dpi"_s << QString::number(PdfDpi);
    }
    job->setArguments(arguments << u"hocr"_s);
    job->setStandardErrorFile(QProcess::nullDevice());
    connect(job, &QProcess::errorOccurred, this, [this, job, page](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            recognitionJobDone(job, page, false);
        }
    });
    connect(job, &QProcess::finished, this, [this, job, page](int exitCode, QProcess::ExitStatus status) {
        recognitionJobDone(job, page, status == QProcess::NormalExit && exitCode == 0);
    });
    m_jobs.append(job);
    job->start();
    job->write(picture);
    job->closeWriteChannel();

    // Preparing a page takes a moment; the next one waits for a turn of the
    // event loop so the window stays responsive while the jobs are started
    QTimer::singleShot(0, this, &Document::startRecognitionJob);
}

void Document::recognitionJobDone(QProcess *job, int page, bool ok)
{
    if (!m_jobs.removeOne(job)) {
        return;
    }
    const QByteArray hocr = ok ? job->readAllStandardOutput() : QByteArray();
    job->deleteLater();

    if (!ok) {
        abandonSave();
        Q_EMIT failed(i18n("The text on page %1 could not be read, so the document was not saved. Save it as pictures instead, without text that can be searched.", page + 1));
        return;
    }

    m_words[page] = parseRecognizedText(hocr, page);
    ++m_pagesRead;
    if (m_pagesRead >= m_pages.size()) {
        startPdf();
        return;
    }
    setBusy(m_busyText, m_pagesRead, m_pages.size());
    startRecognitionJob();
}

void Document::stopRecognition()
{
    m_nextJobPage = m_pages.size(); // nothing more is started
    const QList<QProcess *> jobs = std::exchange(m_jobs, {});
    for (QProcess *job : jobs) {
        job->disconnect(this);
        job->kill();
        job->waitForFinished(1000);
        delete job;
    }
}

QList<Document::Word> Document::parseRecognizedText(const QByteArray &hocr, int page) const
{
    QList<Word> words;
    // The line the words that follow stand on
    QRectF line;
    qreal slope = 0;
    qreal offset = 0;
    qreal size = 0;

    QXmlStreamReader xml(hocr);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement) {
            continue;
        }
        const QString title = xml.attributes().value("title"_L1).toString();
        const bool isWord = xml.attributes().value("class"_L1) == "ocrx_word"_L1;
        const QList<qreal> corners = hocrProperty(title, "bbox"_L1);
        if (corners.size() != 4) {
            continue;
        }
        const QRectF box(QPointF(corners[0], corners[1]), QPointF(corners[2], corners[3]));

        if (!isWord) {
            // Lines, captions and headings alike say where their baseline is,
            // counted from the bottom left corner of their box
            const QList<qreal> baseline = hocrProperty(title, "baseline"_L1);
            if (baseline.size() == 2) {
                line = box;
                slope = baseline[0];
                offset = baseline[1];
                size = hocrProperty(title, "x_size"_L1).value(0);
                if (size < 1) {
                    size = box.height();
                }
            }
            continue;
        }

        Word word{xml.readElementText(QXmlStreamReader::IncludeChildElements).simplified(), box, box.bottom(), box.height()};
        if (word.text.isEmpty() || box.width() < 1 || box.height() < 1) {
            continue;
        }
        if (line.isValid()) {
            word.baseline = line.bottom() + offset + slope * (box.left() - line.left());
            word.size = size;
        }
        // The censored areas were cleared before reading, so nothing should
        // be found in them. This makes sure: no text is ever placed where it
        // touches a censored area.
        const bool censored = std::any_of(m_ops.cbegin(), m_ops.cend(), [&](const Operation &op) {
            return op.page == page && box.intersects(op.rect);
        });
        if (!censored) {
            words.append(word);
        }
    }
    return words;
}

void Document::startPdf()
{
    m_pdfFile = std::make_unique<QTemporaryFile>();
    if (!m_pdfFile->open()) {
        abandonSave();
        Q_EMIT failed(i18n("There is no room for temporary files. Free some disk space and try again."));
        return;
    }
    // One page per turn of the event loop, so the window stays responsive
    m_pdf = std::make_unique<QPdfWriter>(m_pdfFile.get());
    m_savePage = 0;
    setBusy(i18n("Saving document…"), 0, m_pages.size());
    QTimer::singleShot(0, this, &Document::savePdfStep);
}

void Document::savePdfStep()
{
    if (!m_pdf) {
        return; // cancelled since this step was scheduled
    }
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
        // The text that was read goes underneath the picture: programs find
        // and select it there, while what is seen and printed is the picture
        // alone. Each word is stretched to the place it was found in.
        const QList<Word> words = m_words.value(page);
        if (!words.isEmpty()) {
            QPainter &painter = *m_pdfPainter;
            painter.save();
            painter.scale(qreal(m_pdf->width()) / image.width(), qreal(m_pdf->height()) / image.height());
            painter.setPen(Qt::black);
            QFont font = painter.font();
            // No ligatures: "fi" joined into one letter is not found when searching for "first"
            font.setStyleStrategy(QFont::PreferNoShaping);
            for (const Word &word : words) {
                font.setPixelSize(qMax(1, qRound(word.size)));
                const qreal advance = QFontMetricsF(font, m_pdf.get()).horizontalAdvance(word.text);
                if (advance <= 0) {
                    continue;
                }
                painter.save();
                painter.setFont(font);
                painter.translate(word.box.left(), word.baseline);
                painter.scale(word.box.width() / advance, 1);
                painter.drawText(QPointF(0, 0), word.text);
                painter.restore();
            }
            painter.restore();
        }
        m_pdfPainter->drawImage(QRectF(0, 0, m_pdf->width(), m_pdf->height()), image);
    }

    ++m_savePage;
    if (!ok || m_savePage >= m_pages.size()) {
        if (m_pdfPainter->isActive()) {
            m_pdfPainter->end();
        }
        m_pdfPainter.reset();
        m_pdf.reset();
        m_words.clear();
        // What Qt says about the document is replaced by the metadata that is kept, if any
        const QByteArray information = m_isPdf ? m_metadata.pdfInformation() : QByteArray();
        ok = ok && m_pdfFile->flush() && Metadata::rewritePdf(*m_pdfFile, *m_saveFile, information);
        m_pdfFile.reset();
        setBusy(QString());
        finishSave(ok);
        return;
    }
    setBusy(m_busyText, m_savePage, m_pages.size());
    QTimer::singleShot(0, this, &Document::savePdfStep);
}

void Document::cancelSave()
{
    if (saving()) {
        abandonSave();
    }
}

void Document::abandonSave()
{
    stopRecognition();
    if (m_pdfPainter && m_pdfPainter->isActive()) {
        m_pdfPainter->end();
    }
    m_pdfPainter.reset();
    m_pdf.reset();
    m_pdfFile.reset();
    m_words.clear();
    m_saveFile->cancelWriting();
    m_saveFile.reset();
    setBusy(QString());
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
    Q_EMIT busyChanged(); // no longer saving
    if (!ok) {
        Q_EMIT failed(i18n("“%1” could not be saved. Check that there is enough free space and that the folder may be written to.", name));
        return;
    }
    m_modified = false;
    Q_EMIT historyChanged();
    Q_EMIT saved(name);
}
