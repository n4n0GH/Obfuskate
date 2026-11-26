// SPDX-License-Identifier: GPL-3.0-or-later
#include "metadata.h"

#include <QColorSpace>
#include <QFile>
#include <QHash>
#include <QIODevice>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>

#include <KLocalizedString>

#include <exiv2/exiv2.hpp>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
// Nothing longer than this is listed. What people write about a picture is
// shorter; what is longer tends to be another picture.
constexpr qsizetype MaxValueSize = 2000;

// The entries offered for every file of a kind, also where the file has none
const char *const StandardExif[] = {"Exif.Image.ImageDescription", "Exif.Image.Artist", "Exif.Image.Copyright"};
const QStringList StandardPdf{u"Title"_s, u"Author"_s, u"Subject"_s, u"Keywords"_s};

QString fromBytes(const std::string &bytes)
{
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = utf8(QByteArrayView(bytes.data(), qsizetype(bytes.size())));
    if (utf8.hasError()) {
        text = QString::fromLatin1(bytes.data(), qsizetype(bytes.size()));
    }
    while (text.endsWith(QChar(u'\0'))) {
        text.chop(1);
    }
    return text;
}

std::string toBytes(const QString &text)
{
    return text.toUtf8().toStdString();
}

// Several values in one field are shown, and typed, with commas between them
QStringList listed(const QString &text)
{
    QStringList parts;
    for (const QString &part : text.split(u',')) {
        if (!part.trimmed().isEmpty()) {
            parts.append(part.trimmed());
        }
    }
    return parts;
}

bool showsThePicture(const QString &name)
{
    return name.contains("thumbnail"_L1, Qt::CaseInsensitive) || name.contains("preview"_L1, Qt::CaseInsensitive)
        || name.contains("xmpGImg"_L1, Qt::CaseInsensitive);
}

// Whether an entry a camera or a program wrote may be listed. Left out is
// what describes how the opened file is built, which is not true of the copy,
// what holds other pictures, and what only its maker can read.
bool isListed(const Exiv2::Exifdatum &datum)
{
    static const QSet<QString> groups{u"Image"_s, u"Photo"_s, u"GPSInfo"_s};
    static const QSet<QString> structure{
        u"NewSubfileType"_s, u"SubfileType"_s, u"ImageWidth"_s, u"ImageLength"_s, u"BitsPerSample"_s, u"Compression"_s,
        u"PhotometricInterpretation"_s, u"Thresholding"_s, u"CellWidth"_s, u"CellLength"_s, u"FillOrder"_s, u"StripOffsets"_s, u"Orientation"_s,
        u"SamplesPerPixel"_s, u"RowsPerStrip"_s, u"StripByteCounts"_s, u"XResolution"_s, u"YResolution"_s, u"PlanarConfiguration"_s,
        u"ResolutionUnit"_s, u"TransferFunction"_s, u"Predictor"_s, u"WhitePoint"_s, u"PrimaryChromaticities"_s, u"ColorMap"_s, u"TileWidth"_s,
        u"TileLength"_s, u"TileOffsets"_s, u"TileByteCounts"_s, u"SubIFDs"_s, u"ExtraSamples"_s, u"SampleFormat"_s, u"JPEGTables"_s, u"JPEGProc"_s,
        u"JPEGInterchangeFormat"_s, u"JPEGInterchangeFormatLength"_s, u"YCbCrCoefficients"_s, u"YCbCrSubSampling"_s, u"YCbCrPositioning"_s,
        u"ReferenceBlackWhite"_s, u"XMLPacket"_s, u"IPTCNAA"_s, u"ImageResources"_s, u"ExifTag"_s, u"InterColorProfile"_s, u"GPSTag"_s,
        u"InteroperabilityTag"_s, u"PrintImageMatching"_s, u"MakerNote"_s, u"PixelXDimension"_s, u"PixelYDimension"_s, u"ExifVersion"_s,
        u"FlashpixVersion"_s, u"ColorSpace"_s, u"ComponentsConfiguration"_s, u"CompressedBitsPerPixel"_s,
    };
    const QString name = QString::fromStdString(datum.tagName());
    if (!groups.contains(QString::fromStdString(datum.groupName())) || structure.contains(name)) {
        return false;
    }
    if (name.startsWith("0x"_L1) || showsThePicture(name)) {
        return false;
    }
    if (qsizetype(datum.size()) > MaxValueSize || (datum.typeId() == Exiv2::undefined && datum.size() > 64)) {
        return false;
    }
    return true;
}

bool isListed(const Exiv2::Iptcdatum &datum)
{
    const QString name = QString::fromStdString(datum.tagName());
    // The envelope says how the entries are stored, not anything about the picture
    return datum.recordName() == "Application2" && name != "RecordVersion"_L1 && !showsThePicture(name) && qsizetype(datum.size()) <= MaxValueSize;
}

// "Xmp.xmpMM.History[1]/stEvt:action" belongs to the entry "Xmp.xmpMM.History"
QString topKey(const std::string &key)
{
    const QString full = QString::fromStdString(key);
    static const QRegularExpression nested(u"[\\[/]"_s);
    const qsizetype at = full.indexOf(nested);
    return at < 0 ? full : full.left(at);
}

bool isList(Exiv2::TypeId type)
{
    return type == Exiv2::xmpBag || type == Exiv2::xmpSeq || type == Exiv2::xmpAlt;
}

// A date as a PDF document writes it, "D:20240501100000+02'00'", in the form
// people read and type, "2024-05-01T10:00:00+02:00". Empty for anything else.
QString pdfDateToText(const QString &date)
{
    static const QRegularExpression form(u"^D:(\\d{4})(\\d{2})?(\\d{2})?(\\d{2})?(\\d{2})?(\\d{2})?(?:(Z)|([+-])(\\d{2})'?(\\d{2})?'?)?$"_s);
    const QRegularExpressionMatch match = form.match(date.trimmed());
    if (!match.hasMatch()) {
        return QString();
    }
    const auto part = [&match](int index, const QString &fallback) {
        return match.captured(index).isEmpty() ? fallback : match.captured(index);
    };
    QString text = u"%1-%2-%3T%4:%5:%6"_s.arg(match.captured(1), part(2, u"01"_s), part(3, u"01"_s), part(4, u"00"_s), part(5, u"00"_s), part(6, u"00"_s));
    if (!match.captured(7).isEmpty()) {
        text += u'Z';
    } else if (!match.captured(8).isEmpty()) {
        text += match.captured(8) + match.captured(9) + u':' + part(10, u"00"_s);
    }
    return text;
}

QString textToPdfDate(const QString &text)
{
    static const QRegularExpression form(u"^(\\d{4})-(\\d{2})-(\\d{2})(?:[T ](\\d{2}):(\\d{2})(?::(\\d{2}))?)?\\s*(?:(Z)|([+-])(\\d{2}):?(\\d{2}))?$"_s);
    const QRegularExpressionMatch match = form.match(text.trimmed());
    if (!match.hasMatch()) {
        return QString();
    }
    const auto part = [&match](int index) {
        return match.captured(index).isEmpty() ? u"00"_s : match.captured(index);
    };
    QString date = u"D:"_s + match.captured(1) + match.captured(2) + match.captured(3) + part(4) + part(5) + part(6);
    if (!match.captured(7).isEmpty()) {
        date += u'Z';
    } else if (!match.captured(8).isEmpty()) {
        date += match.captured(8) + match.captured(9) + u'\'' + match.captured(10) + u'\'';
    }
    return date;
}

// Text as a PDF document stores it: plain where it is plain, else as UTF-16
QByteArray pdfString(const QString &text)
{
    const bool plain = std::all_of(text.cbegin(), text.cend(), [](QChar c) {
        return c.unicode() >= 0x20 && c.unicode() <= 0x7e;
    });
    if (plain) {
        QByteArray string = text.toLatin1();
        string.replace('\\', "\\\\").replace('(', "\\(").replace(')', "\\)");
        return '(' + string + ')';
    }
    QByteArray string = "<FEFF";
    for (const QChar c : text) {
        string += QByteArray::number(c.unicode(), 16).rightJustified(4, '0').toUpper();
    }
    return string + '>';
}

QByteArray pdfName(const QString &name)
{
    QByteArray result = "/";
    const QByteArray bytes = name.toUtf8();
    for (const char c : bytes) {
        const bool regular = c > 0x20 && c < 0x7f && !QByteArrayView("#/%()<>[]{}").contains(c);
        result += regular ? QByteArray(1, c) : '#' + QByteArray::number(uchar(c), 16).rightJustified(2, '0').toUpper();
    }
    return result;
}

QString pdfLabel(const QString &key)
{
    if (key == "Title"_L1) {
        return i18nc("@label an entry of the metadata of a document", "Title");
    }
    if (key == "Author"_L1) {
        return i18nc("@label an entry of the metadata of a document", "Author");
    }
    if (key == "Subject"_L1) {
        return i18nc("@label an entry of the metadata of a document", "Subject");
    }
    if (key == "Keywords"_L1) {
        return i18nc("@label an entry of the metadata of a document", "Keywords");
    }
    if (key == "Creator"_L1) {
        return i18nc("@label the program a document was written in", "Written with");
    }
    if (key == "Producer"_L1) {
        return i18nc("@label the program that turned a document into a PDF document", "Made into PDF with");
    }
    if (key == "CreationDate"_L1) {
        return i18nc("@label the date a document was made", "Created");
    }
    if (key == "ModDate"_L1) {
        return i18nc("@label the date a document was last changed", "Changed");
    }
    return key;
}

QString exifLabel(const std::string &key)
{
    if (key == StandardExif[0]) {
        return i18nc("@label an entry of the metadata of a picture", "Description");
    }
    if (key == StandardExif[1]) {
        return i18nc("@label an entry of the metadata of a picture", "Author");
    }
    return i18nc("@label an entry of the metadata of a picture", "Copyright");
}
}

struct Metadata::Private {
    Exiv2::ExifData exif;
    Exiv2::IptcData iptc;
    Exiv2::XmpData xmp;
    // Dates of a PDF document exactly as it has them, by the key of their entry
    QHash<QString, QString> pdfDates;
};

Metadata::Metadata()
    : d(std::make_unique<Private>())
{
}

Metadata::~Metadata() = default;
Metadata::Metadata(Metadata &&other) noexcept = default;
Metadata &Metadata::operator=(Metadata &&other) noexcept = default;

bool Metadata::set(int index, bool kept, const QString &value)
{
    if (index < 0 || index >= m_entries.size()) {
        return false;
    }
    Entry &entry = m_entries[index];
    const QString text = entry.editable ? value : entry.value;
    // The text of an entry that is not kept is remembered, but changes nothing in a saved file
    const bool changed = entry.kept != kept || (kept && entry.value != text);
    entry.kept = kept;
    entry.value = text;
    return changed;
}

QImage Metadata::withoutText(const QImage &image)
{
    if (image.isNull() || image.textKeys().isEmpty()) {
        return image;
    }
    // Text cannot be taken out of a picture, so the pixels move to a new one
    QImage plain = QImage(image.constBits(), image.width(), image.height(), image.bytesPerLine(), image.format()).copy();
    plain.setColorTable(image.colorTable());
    plain.setColorSpace(image.colorSpace());
    plain.setDotsPerMeterX(image.dotsPerMeterX());
    plain.setDotsPerMeterY(image.dotsPerMeterY());
    plain.setDevicePixelRatio(image.devicePixelRatio());
    return plain;
}

void Metadata::readPicture(const QString &path, QImage &image)
{
    *d = Private();
    m_entries.clear();

    if (!path.isEmpty()) {
        try {
            Exiv2::LogMsg::setLevel(Exiv2::LogMsg::mute);
            const auto file = Exiv2::ImageFactory::open(QFile::encodeName(path).toStdString());
            file->readMetadata();
            d->exif = file->exifData();
            d->iptc = file->iptcData();
            d->xmp = file->xmpData();
        } catch (const std::exception &) {
            // A file that cannot be read this way simply has nothing to list
            *d = Private();
        }
    }

    const QString pictureGroup = i18nc("@title:group metadata about a picture and the camera that took it", "Picture and camera");
    const QString placeGroup = i18nc("@title:group metadata about where a picture was taken", "Place");

    for (const char *const key : StandardExif) {
        m_entries.append(Entry{Exif, QString::fromLatin1(key), pictureGroup, exifLabel(key), QString(), QString(), true, false});
    }
    try {
        for (Entry &entry : m_entries) {
            const auto found = d->exif.findKey(Exiv2::ExifKey(entry.key.toStdString()));
            if (found != d->exif.end() && found->typeId() == Exiv2::asciiString) {
                entry.original = entry.value = fromBytes(found->toString());
            }
        }
        QList<Entry> places;
        for (const Exiv2::Exifdatum &datum : d->exif) {
            const std::string key = datum.key();
            if (!isListed(datum) || std::find(std::begin(StandardExif), std::end(StandardExif), key) != std::end(StandardExif)) {
                continue;
            }
            const bool editable = datum.typeId() == Exiv2::asciiString;
            QString value = fromBytes(editable ? datum.toString() : datum.print(&d->exif)).simplified();
            if (const auto *comment = dynamic_cast<const Exiv2::CommentValue *>(&datum.value())) {
                value = fromBytes(comment->comment()).simplified(); // without the note on how it is stored
            }
            if (value.isEmpty()) {
                continue;
            }
            const bool place = datum.groupName() == "GPSInfo";
            const Entry entry{Exif, QString::fromStdString(key), place ? placeGroup : pictureGroup, fromBytes(datum.tagLabel()), value, value, editable, false};
            (place ? places : m_entries).append(entry);
        }
        m_entries.append(places);

        // A field can be there several times, as keywords are: one entry for all of them
        QStringList seen;
        for (const Exiv2::Iptcdatum &datum : d->iptc) {
            const QString key = QString::fromStdString(datum.key());
            if (!isListed(datum) || seen.contains(key)) {
                continue;
            }
            seen.append(key);
            QStringList values;
            for (const Exiv2::Iptcdatum &other : d->iptc) {
                if (other.key() == datum.key()) {
                    values.append(fromBytes(other.toString()).simplified());
                }
            }
            const QString value = values.join(", "_L1);
            if (value.isEmpty()) {
                continue;
            }
            m_entries.append(Entry{Iptc, key, i18nc("@title:group metadata in the IPTC standard, used by the press", "Press information (IPTC)"), fromBytes(datum.tagLabel()), value, value, datum.typeId() == Exiv2::string, false});
        }

        // A structured entry comes as several; they are kept or left out together
        seen.clear();
        for (const Exiv2::Xmpdatum &datum : d->xmp) {
            const QString key = topKey(datum.key());
            if (seen.contains(key)) {
                continue;
            }
            seen.append(key);
            QStringList values;
            qsizetype size = 0;
            int parts = 0;
            for (const Exiv2::Xmpdatum &other : d->xmp) {
                if (topKey(other.key()) != key) {
                    continue;
                }
                ++parts;
                size += qsizetype(other.size());
                // The first of several languages; the lists and structures as they are
                const QString value = fromBytes(other.typeId() == Exiv2::langAlt ? other.toString(0) : other.toString()).simplified();
                if (!value.isEmpty() && !value.startsWith("type="_L1)) {
                    values.append(value);
                }
            }
            const QString value = values.join(", "_L1);
            if (showsThePicture(key) || size > MaxValueSize || value.isEmpty()) {
                continue;
            }
            const Exiv2::TypeId type = datum.typeId();
            const bool editable = parts == 1 && (type == Exiv2::xmpText || type == Exiv2::langAlt || isList(type));
            QString label = fromBytes(datum.tagLabel());
            if (label.isEmpty()) {
                label = QString::fromStdString(datum.groupName() + ":" + datum.tagName());
            }
            m_entries.append(Entry{Xmp, key, i18nc("@title:group metadata in the XMP standard, written by editing programs", "Description (XMP)"), label, value, value, editable, false});
        }
    } catch (const std::exception &) {
        // An entry that cannot be made sense of ends the list; what was read so far stands
    }

    // What the picture formats themselves hold, such as the comment of a PNG
    // file. Qt copies these into every file it writes unless they are taken out.
    const QStringList textKeys = image.textKeys();
    for (const QString &key : textKeys) {
        const QString value = image.text(key);
        // The first two are how PNG files carry what was read above
        if (key.startsWith("Raw profile type"_L1) || key.startsWith("XML:"_L1) || value.isEmpty() || value.size() > MaxValueSize) {
            continue;
        }
        m_entries.append(Entry{Text, key, i18nc("@title:group named pieces of text stored in a picture file", "Text"), key, value, value, true, false});
    }
    image = withoutText(image);
}

void Metadata::readPdf(const QString &path)
{
    *d = Private();
    m_entries.clear();

    // All entries of the document information, one "Key:   value" per line, dates as they are stored
    QMap<QString, QString> found;
    QStringList order;
    QProcess info;
    info.start(u"pdfinfo"_s, {u"-custom"_s, u"-rawdates"_s, u"-enc"_s, u"UTF-8"_s, path});
    if (info.waitForStarted(5000) && info.waitForFinished(5000) && info.exitStatus() == QProcess::NormalExit && info.exitCode() == 0) {
        static const QRegularExpression line(u"^([^:\\s][^:]*):\\s*(.*)$"_s);
        const QStringList lines = QString::fromUtf8(info.readAllStandardOutput()).split(u'\n', Qt::SkipEmptyParts);
        for (const QString &text : lines) {
            const QRegularExpressionMatch match = line.match(text);
            if (match.hasMatch() && !found.contains(match.captured(1))) {
                found.insert(match.captured(1), match.captured(2).trimmed());
                order.append(match.captured(1));
            }
        }
    } else {
        info.kill();
        info.waitForFinished(1000);
    }

    QStringList keys = StandardPdf;
    for (const QString &key : {u"Creator"_s, u"Producer"_s, u"CreationDate"_s, u"ModDate"_s}) {
        if (found.contains(key)) {
            keys.append(key);
        }
    }
    for (const QString &key : std::as_const(order)) {
        if (!keys.contains(key)) {
            keys.append(key);
        }
    }

    const QString group = i18nc("@title:group metadata of a document", "Document");
    for (const QString &key : std::as_const(keys)) {
        QString value = found.value(key);
        if (value.size() > MaxValueSize) {
            continue;
        }
        const QString date = pdfDateToText(value);
        if (!date.isEmpty()) {
            d->pdfDates.insert(key, value);
            value = date;
        }
        if (value.isEmpty() && !StandardPdf.contains(key)) {
            continue;
        }
        m_entries.append(Entry{Pdf, key, group, pdfLabel(key), value, value, true, false});
    }
}

QMap<QString, QString> Metadata::pictureText() const
{
    QMap<QString, QString> text;
    for (const Entry &entry : m_entries) {
        if (entry.kind == Text && entry.kept && !entry.value.isEmpty()) {
            text.insert(entry.key, entry.value);
        }
    }
    return text;
}

bool Metadata::writeToPicture(QByteArray &file, const QString &suffix) const
{
    static const QStringList holding{u"jpg"_s, u"jpeg"_s, u"png"_s, u"webp"_s, u"tif"_s, u"tiff"_s};
    if (!holding.contains(suffix)) {
        return true;
    }
    try {
        Exiv2::ExifData exif;
        Exiv2::IptcData iptc;
        Exiv2::XmpData xmp;
        for (const Entry &entry : m_entries) {
            if (!entry.kept || entry.value.isEmpty()) {
                continue;
            }
            // An entry that was not changed is copied as it is, which keeps
            // numbers and the like exact; a changed one is made from its text
            const bool changed = entry.value != entry.original;
            const std::string key = entry.key.toStdString();
            if (entry.kind == Exif) {
                const auto found = d->exif.findKey(Exiv2::ExifKey(key));
                if (!changed && found != d->exif.end()) {
                    exif.add(*found);
                } else {
                    Exiv2::Exifdatum datum{Exiv2::ExifKey(key)};
                    datum.setValue(toBytes(entry.value));
                    exif.add(datum);
                }
            } else if (entry.kind == Iptc) {
                const Exiv2::IptcKey iptcKey(key);
                if (!changed) {
                    for (const Exiv2::Iptcdatum &datum : d->iptc) {
                        if (datum.key() == key) {
                            iptc.add(datum);
                        }
                    }
                    continue;
                }
                const bool several = Exiv2::IptcDataSets::dataSetRepeatable(iptcKey.tag(), iptcKey.record());
                const QStringList values = several ? listed(entry.value) : QStringList{entry.value};
                for (const QString &value : values) {
                    Exiv2::Iptcdatum datum(iptcKey);
                    datum.setValue(toBytes(value));
                    iptc.add(datum);
                }
            } else if (entry.kind == Xmp) {
                if (!changed) {
                    for (const Exiv2::Xmpdatum &datum : d->xmp) {
                        if (topKey(datum.key()) == entry.key) {
                            xmp.add(datum);
                        }
                    }
                    continue;
                }
                const auto found = d->xmp.findKey(Exiv2::XmpKey(key));
                if (found == d->xmp.end()) {
                    continue;
                }
                const auto value = Exiv2::Value::create(found->typeId());
                if (isList(found->typeId())) {
                    const QStringList parts = listed(entry.value);
                    for (const QString &part : parts) {
                        value->read(toBytes(part));
                    }
                } else {
                    value->read(toBytes(entry.value));
                }
                xmp.add(Exiv2::XmpKey(key), value.get());
            }
        }
        if (exif.empty() && iptc.empty() && xmp.empty()) {
            return true;
        }
        // Says which letters the press information is written in
        const auto letters = d->iptc.findKey(Exiv2::IptcKey("Iptc.Envelope.CharacterSet"));
        if (!iptc.empty() && letters != d->iptc.end()) {
            iptc.add(*letters);
        }

        const auto picture = Exiv2::ImageFactory::open(reinterpret_cast<const Exiv2::byte *>(file.constData()), size_t(file.size()));
        picture->readMetadata();
        picture->setExifData(exif);
        picture->setIptcData(iptc);
        picture->setXmpData(xmp);
        picture->writeMetadata();

        Exiv2::BasicIo &result = picture->io();
        if (result.open() != 0) {
            return false;
        }
        QByteArray written(qsizetype(result.size()), Qt::Uninitialized);
        const size_t count = result.read(reinterpret_cast<Exiv2::byte *>(written.data()), size_t(written.size()));
        result.close();
        if (count != size_t(written.size()) || written.isEmpty()) {
            return false;
        }
        file = written;
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

QByteArray Metadata::pdfInformation() const
{
    QByteArray dictionary;
    for (const Entry &entry : m_entries) {
        if (entry.kind != Pdf || !entry.kept || entry.value.isEmpty()) {
            continue;
        }
        QString value = entry.value;
        if (d->pdfDates.contains(entry.key)) {
            // A date goes back the way it was stored; a changed one in that form if it still is a date
            const QString date = entry.value == entry.original ? d->pdfDates.value(entry.key) : textToPdfDate(entry.value);
            if (!date.isEmpty()) {
                value = date;
            }
        }
        dictionary += pdfName(entry.key) + ' ' + pdfString(value) + '\n';
    }
    return dictionary.isEmpty() ? dictionary : "<<\n" + dictionary + ">>";
}

// QPdfWriter always says which version of Qt wrote a document and when, in
// two places, and cannot be told what else to say. So the document it wrote
// is copied object by object, with the information dictionary replaced and
// the second place, an XMP packet, taken out. The table at the end, which
// says where each object starts, is written anew.
bool Metadata::rewritePdf(QIODevice &in, QIODevice &out, const QByteArray &information)
{
    const qint64 size = in.size();
    if (!in.seek(qMax<qint64>(0, size - 64))) {
        return false;
    }
    static const QRegularExpression end(u"startxref\\s+(\\d+)\\s+%%EOF\\s*$"_s);
    const QRegularExpressionMatch endMatch = end.match(QString::fromLatin1(in.readAll()));
    const qint64 tableAt = endMatch.captured(1).toLongLong();
    if (!endMatch.hasMatch() || tableAt <= 0 || tableAt >= size || !in.seek(tableAt)) {
        return false;
    }

    // "xref", "0 <count>", then one line per object: where it starts, and whether it is in use
    const QByteArray table = in.readAll();
    const qsizetype trailerAt = table.indexOf("trailer");
    const qsizetype trailerEnd = table.indexOf("startxref");
    if (!table.startsWith("xref") || trailerAt < 0 || trailerEnd < trailerAt) {
        return false;
    }
    const QList<QByteArray> lines = table.left(trailerAt).split('\n');
    const QList<QByteArray> range = lines.value(1).simplified().split(' ');
    const int count = range.value(1).toInt();
    if (range.size() != 2 || range.value(0) != "0" || count < 2 || lines.size() < count + 2) {
        return false;
    }
    struct Object {
        qint64 start;
        int number;
    };
    QList<Object> objects;
    QList<QByteArray> rows;
    for (int number = 0; number < count; ++number) {
        const QByteArray row = lines.value(number + 2).simplified();
        const QList<QByteArray> parts = row.split(' ');
        if (parts.size() != 3) {
            return false;
        }
        rows.append(row);
        if (parts[2] == "n") {
            const qint64 start = parts[0].toLongLong();
            if (start <= 0 || start >= tableAt) {
                return false;
            }
            objects.append(Object{start, number});
        }
    }
    std::sort(objects.begin(), objects.end(), [](const Object &a, const Object &b) {
        return a.start < b.start;
    });
    if (objects.isEmpty()) {
        return false;
    }

    QByteArray trailer = table.mid(trailerAt, trailerEnd - trailerAt);
    static const QRegularExpression infoReference(u"/Info\\s+(\\d+)\\s+0\\s+R\\s*"_s);
    static const QRegularExpression rootReference(u"/Root\\s+(\\d+)\\s+0\\s+R"_s);
    static const QRegularExpression packetReference(u"/Metadata\\s+(\\d+)\\s+0\\s+R\\s*"_s);
    const QString trailerText = QString::fromLatin1(trailer);
    const QRegularExpressionMatch infoMatch = infoReference.match(trailerText);
    const QRegularExpressionMatch rootMatch = rootReference.match(trailerText);
    if (!infoMatch.hasMatch() || !rootMatch.hasMatch()) {
        return false;
    }
    const int infoNumber = infoMatch.captured(1).toInt();
    const int rootNumber = rootMatch.captured(1).toInt();
    if (information.isEmpty()) {
        trailer = QString(trailerText).remove(infoReference).toLatin1();
    }

    const auto extent = [&](qsizetype index) {
        return (index + 1 < objects.size() ? objects[index + 1].start : tableAt) - objects[index].start;
    };
    // The catalogue of the document points to the XMP packet
    QByteArray root;
    int packetNumber = -1;
    for (qsizetype index = 0; index < objects.size(); ++index) {
        if (objects[index].number != rootNumber) {
            continue;
        }
        if (!in.seek(objects[index].start)) {
            return false;
        }
        const QString text = QString::fromLatin1(in.read(extent(index)));
        const QRegularExpressionMatch packetMatch = packetReference.match(text);
        if (packetMatch.hasMatch()) {
            packetNumber = packetMatch.captured(1).toInt();
        }
        root = QString(text).remove(packetReference).toLatin1();
    }
    if (root.isEmpty()) {
        return false;
    }

    qint64 written = 0;
    const auto write = [&](const QByteArray &bytes) {
        const bool ok = out.write(bytes) == bytes.size();
        written += bytes.size();
        return ok;
    };
    const auto copy = [&](qint64 from, qint64 length) {
        if (!in.seek(from)) {
            return false;
        }
        while (length > 0) {
            const QByteArray bytes = in.read(qMin<qint64>(length, 1 << 20));
            if (bytes.isEmpty() || !write(bytes)) {
                return false;
            }
            length -= bytes.size();
        }
        return true;
    };

    QHash<int, qint64> starts;
    if (!copy(0, objects.constFirst().start)) {
        return false;
    }
    for (qsizetype index = 0; index < objects.size(); ++index) {
        const int number = objects[index].number;
        starts.insert(number, written);
        const QByteArray opening = QByteArray::number(number) + " 0 obj\n";
        bool ok = true;
        if (number == infoNumber) {
            ok = write(opening + (information.isEmpty() ? QByteArray("null") : information) + "\nendobj\n");
        } else if (number == packetNumber) {
            ok = write(opening + "null\nendobj\n");
        } else if (number == rootNumber) {
            ok = write(root);
        } else {
            ok = copy(objects[index].start, extent(index));
        }
        if (!ok) {
            return false;
        }
    }

    const qint64 newTableAt = written;
    QByteArray newTable = "xref\n0 " + QByteArray::number(count) + '\n';
    for (int number = 0; number < count; ++number) {
        if (starts.contains(number)) {
            newTable += QByteArray::number(starts.value(number)).rightJustified(10, '0') + " 00000 n \n";
        } else {
            const QList<QByteArray> parts = rows[number].split(' ');
            newTable += parts[0].rightJustified(10, '0') + ' ' + parts[1].rightJustified(5, '0') + " f \n";
        }
    }
    return write(newTable + trailer + "startxref\n" + QByteArray::number(newTableAt) + "\n%%EOF\n");
}
