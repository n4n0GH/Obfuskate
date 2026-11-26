// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QRect>
#include <QSize>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "metadata.h"

#include <memory>

class QPainter;
class QPdfWriter;
class QProcess;
class QSaveFile;
class QTemporaryDir;
class QTemporaryFile;

/**
 * The image or PDF being censored.
 *
 * Every page is kept as an untouched original plus a list of censoring
 * operations. Nothing is written back to the opened file: saving always
 * renders the pages into a new file, and PDF pages are saved as flat
 * pictures so no text survives underneath a bar.
 *
 * A saved PDF document can be made searchable: the text is then read back
 * from the censored pictures, never taken from the original.
 *
 * What the opened file says about itself, its metadata, is listed but not
 * written into the saved file, except for the entries marked as kept.
 */
class Document : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool loaded READ loaded NOTIFY contentChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY contentChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY contentChanged)
    Q_PROPERTY(bool isPdf READ isPdf NOTIFY contentChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY historyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString busyText READ busyText NOTIFY busyChanged)
    Q_PROPERTY(int busyDone READ busyDone NOTIFY busyChanged)
    Q_PROPERTY(int busyTotal READ busyTotal NOTIFY busyChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY busyChanged)
    Q_PROPERTY(QVariantList metadata READ metadata NOTIFY metadataChanged)

public:
    enum Tool {
        Fill,
        Blur,
    };
    Q_ENUM(Tool)

    explicit Document(QObject *parent = nullptr);
    ~Document() override;

    bool loaded() const { return !m_pages.isEmpty(); }
    int pageCount() const { return m_pages.size(); }
    QString fileName() const { return m_fileName; }
    bool isPdf() const { return m_isPdf; }
    bool modified() const { return m_modified; }
    bool canUndo() const { return !m_ops.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool busy() const { return !m_busyText.isEmpty(); }
    QString busyText() const { return m_busyText; }
    int busyDone() const { return m_busyDone; }
    int busyTotal() const { return m_busyTotal; }
    /// A file is being written, which cancelSave() can stop
    bool saving() const { return m_saveFile != nullptr; }

    Q_INVOKABLE void open(const QUrl &url);
    Q_INVOKABLE bool clipboardHasImage() const;
    Q_INVOKABLE void openClipboard();
    Q_INVOKABLE void copyToClipboard(int page);

    Q_INVOKABLE void addOperation(int page, const QRectF &rect, Document::Tool tool);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    /// A file next to the original that does not overwrite it
    Q_INVOKABLE QUrl suggestedSaveUrl() const;
    /// Whether saving to @p url writes a PDF document rather than a picture
    Q_INVOKABLE bool savesAsPdf(const QUrl &url) const;
    /// Writes a PDF with all pages, or a picture of @p currentPage, depending on the file extension.
    /// With @p searchable, the text visible in the censored pages of a PDF is read and added to it.
    Q_INVOKABLE void save(const QUrl &url, int currentPage, bool searchable = false);
    /// Stops the save in progress. Nothing is written, and a file being replaced stays as it was.
    Q_INVOKABLE void cancelSave();
    /// Whether text can be read from pages here, so that a searchable PDF can be offered
    Q_INVOKABLE bool textRecognitionAvailable();

    /// The metadata of the opened file, an object per entry: the "group" it is listed under, its
    /// "label" and "value", whether its value is "editable", and whether it is "kept" in a saved file
    QVariantList metadata() const;
    /// Takes "kept" and "value" for every entry, in the order of metadata()
    Q_INVOKABLE void setMetadata(const QVariantList &entries);

    QSize pageSize(int page) const;
    /// The page with all its operations applied
    QImage composed(int page);

Q_SIGNALS:
    void contentChanged();
    void historyChanged();
    void busyChanged();
    void metadataChanged();
    /// The pixels of @p page changed; views showing another page should switch to it
    void pageEdited(int page);
    void failed(const QString &message);
    void saved(const QString &fileName);

private:
    struct Page {
        QImage image; // in memory, or …
        QString file; // … loaded from the temporary folder on demand
        QSize size;
    };
    struct Operation {
        int page;
        QRect rect;
        Tool tool;
    };
    /// A word read from a censored page, placed in the pixels of that page
    struct Word {
        QString text;
        QRectF box;
        qreal baseline; // where the letters stand, at the left edge of the box
        qreal size; // height of the letters of its line
    };

    void setBusy(const QString &text, int done = 0, int total = 0);
    void setContent(QList<Page> pages, const QUrl &source, const QString &fileName, bool isPdf, std::unique_ptr<QTemporaryDir> dir, Metadata metadata);
    void openPdf(const QString &path);
    void pdfRendered(const QString &path, bool ok);
    QImage render(int page) const;
    static void apply(QImage &image, const Operation &op);
    QString findRecognitionLanguages();
    void startRecognition();
    void startRecognitionJob();
    void recognitionJobDone(QProcess *job, int page, bool ok);
    void stopRecognition();
    QList<Word> parseRecognizedText(const QByteArray &hocr, int page) const;
    void startPdf();
    void savePdfStep();
    void abandonSave();
    void finishSave(bool ok);

    QList<Page> m_pages;
    std::unique_ptr<QTemporaryDir> m_dir;
    QUrl m_source;
    QString m_fileName;
    bool m_isPdf = false;
    bool m_modified = false;

    QList<Operation> m_ops;
    QList<Operation> m_redo;
    Metadata m_metadata;

    int m_cachePage = -1;
    QImage m_cache;

    QString m_busyText;
    int m_busyDone = 0;
    int m_busyTotal = 0;

    QProcess *m_process = nullptr;
    std::unique_ptr<QTemporaryDir> m_pendingDir;

    std::unique_ptr<QSaveFile> m_saveFile;
    // QPdfWriter writes here; the document goes on into m_saveFile with the metadata that is kept
    std::unique_ptr<QTemporaryFile> m_pdfFile;
    std::unique_ptr<QPdfWriter> m_pdf;
    std::unique_ptr<QPainter> m_pdfPainter;
    int m_savePage = 0;

    // Reading the text of the pages before a searchable PDF is written
    QStringList m_languages;
    QList<QProcess *> m_jobs;
    QList<QList<Word>> m_words; // by page; empty unless the PDF is to be searchable
    int m_nextJobPage = 0;
    int m_pagesRead = 0;
};
