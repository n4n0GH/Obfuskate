// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QMap>
#include <QString>

#include <memory>

class QIODevice;

/**
 * What a file says about itself besides what it shows: who made it, with
 * what, when and where.
 *
 * The entries of the opened file are listed here. None of them is written
 * into a saved copy unless it has been marked as kept, and the text of an
 * entry can be changed before it is.
 *
 * Embedded previews of the picture and the notes of camera makers are never
 * listed, and so never kept: they can show what was censored.
 */
class Metadata
{
public:
    enum Kind {
        Exif, // set by cameras: what took the picture, when and where
        Iptc, // descriptions used by the press
        Xmp, // descriptions written by editing programs
        Text, // named pieces of text in a picture file, such as a comment
        Pdf, // the information of a PDF document
    };

    struct Entry {
        Kind kind;
        QString key; // what the file calls it, such as Exif.Image.Artist
        QString group; // the heading it is listed under
        QString label;
        QString original; // the value in the opened file; empty when it has none
        QString value; // the value to write
        bool editable = false;
        bool kept = false;
    };

    Metadata();
    ~Metadata();
    Metadata(Metadata &&other) noexcept;
    Metadata &operator=(Metadata &&other) noexcept;

    /// Lists the entries of the picture file at @p path, which may be empty for a
    /// picture that is not from a file, and takes the text stored in @p image out of it
    void readPicture(const QString &path, QImage &image);
    /// Lists the information of the PDF document at @p path
    void readPdf(const QString &path);

    const QList<Entry> &entries() const { return m_entries; }
    /// Returns whether that changed anything
    bool set(int index, bool kept, const QString &value);

    /// @p image with none of the text a picture file can carry along
    static QImage withoutText(const QImage &image);
    /// The kept pieces of text, for the writer of a picture file to add
    QMap<QString, QString> pictureText() const;
    /// Adds the kept entries to the finished picture file in @p file, where files
    /// ending in @p suffix can hold them. Returns false when that did not work.
    bool writeToPicture(QByteArray &file, const QString &suffix) const;

    /// The kept entries as the information dictionary of a PDF document; empty without any
    QByteArray pdfInformation() const;
    /// Copies the PDF document QPdfWriter wrote to @p in into @p out, with
    /// @p information in place of what Qt says about the document
    static bool rewritePdf(QIODevice &in, QIODevice &out, const QByteArray &information);

private:
    struct Private;
    std::unique_ptr<Private> d;
    QList<Entry> m_entries;
};
