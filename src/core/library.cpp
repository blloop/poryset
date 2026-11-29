#include "core/library.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>

namespace poryset {

namespace {

const QString kFormatName = QStringLiteral("poryset-library");
constexpr int kLayerHexLength = kPixelsPerLayer * 4; // 1024

QString encodeLayer(const LayerBlock &block) {
    static const char digits[] = "0123456789abcdef";
    QByteArray out;
    out.reserve(kLayerHexLength);
    for (GbaColor c : block) {
        const quint16 v = c.raw();
        out.append(digits[(v >> 12) & 0xF]);
        out.append(digits[(v >> 8) & 0xF]);
        out.append(digits[(v >> 4) & 0xF]);
        out.append(digits[v & 0xF]);
    }
    return QString::fromLatin1(out);
}

bool decodeLayer(const QString &hex, LayerBlock &pixels) {
    if (hex.size() != kLayerHexLength) {
        return false;
    }
    for (int i = 0; i < kPixelsPerLayer; ++i) {
        bool ok = false;
        const uint value = hex.mid(i * 4, 4).toUInt(&ok, 16);
        if (!ok) {
            return false;
        }
        pixels[i] = GbaColor::fromRaw(static_cast<quint16>(value));
    }
    return true;
}

QString timeToString(const QDateTime &t) {
    return t.toUTC().toString(Qt::ISODate);
}

QDateTime timeFromJson(const QJsonValue &v) {
    QDateTime t = QDateTime::fromString(v.toString(), Qt::ISODate);
    return t.isValid() ? t : QDateTime::currentDateTimeUtc();
}

QDateTime nowUtc() {
    // Whole seconds, so values survive the ISO round trip unchanged.
    QDateTime t = QDateTime::currentDateTimeUtc();
    t.setTime(QTime(t.time().hour(), t.time().minute(), t.time().second()));
    return t;
}

} // namespace

// ---------------------------------------------------------------------------

Library::Library(const QString &filePath, QObject *parent)
    : QObject(parent),
      m_filePath(filePath) {}

QString Library::defaultFilePath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("library.json"));
}

const LibraryMetatile *Library::metatile(const QUuid &id) const {
    for (const LibraryMetatile &m : m_metatiles) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

std::optional<QUuid> Library::findMetatile(const LayerBlock &pixels) const {
    for (const LibraryMetatile &m : m_metatiles) {
        if (m.pixels == pixels) return m.id;
    }
    return std::nullopt;
}

LayerGrid Library::selectionGrid(const MetatileSelection &selection) const {
    if (selection.isEmpty() || selection.ids.size() != selection.width * selection.height) {
        return LayerGrid();
    }
    LayerGrid grid(selection.width, selection.height);
    for (int i = 0; i < selection.ids.size(); ++i) {
        if (const LibraryMetatile *m = metatile(selection.ids[i])) {
            grid.block(i % selection.width, i / selection.width) = m->pixels;
        }
    }
    return grid;
}

bool Library::checkWritable(QString *error) const {
    if (m_readOnly) {
        if (error) {
            *error = tr("The library was saved by a newer version of poryset, so it is read-only. "
                        "No changes can be made.");
        }
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Mutations

MetatileSaveResult Library::saveMetatile(const QUuid &id, const LayerBlock &pixels) {
    MetatileSaveResult result;
    if (!checkWritable(&result.error)) return result;
    if (isBlockEmpty(pixels)) {
        result.error = tr("This metatile is completely transparent. Paint something before saving it.");
        return result;
    }
    const QDateTime now = nowUtc();
    QVector<LibraryMetatile> next = m_metatiles;

    if (id.isNull()) {
        if (const std::optional<QUuid> existing = findMetatile(pixels)) {
            result.ok = true;
            result.id = *existing;
            result.matchedExisting = true; // nothing added
            return result;
        }
        LibraryMetatile m;
        m.id = QUuid::createUuid();
        m.pixels = pixels;
        m.created = m.modified = now;
        next.append(m);
        result.id = m.id;
        result.ok = commit(next, &result.error);
        return result;
    }

    for (LibraryMetatile &m : next) {
        if (m.id != id) continue;
        result.id = id;
        if (m.pixels == pixels) {
            result.ok = true; // unchanged
            return result;
        }
        m.pixels = pixels;
        m.modified = now;
        result.ok = commit(next, &result.error);
        return result;
    }
    result.error = tr("That metatile is no longer in the library.");
    return result;
}

MetatileBatchResult Library::saveMetatiles(const QVector<LibraryMetatile> &metatiles) {
    MetatileBatchResult result;
    if (!checkWritable(&result.error)) return result;
    const QDateTime now = nowUtc();
    QVector<LibraryMetatile> next = m_metatiles;
    for (const LibraryMetatile &m : metatiles) {
        if (isBlockEmpty(m.pixels)) {
            result.error = tr("Metatile %1 is completely transparent. Paint something in it, or delete it.")
                               .arg(m.id.toString(QUuid::WithoutBraces).left(8));
            return result;
        }
        LibraryMetatile *existing = nullptr;
        for (LibraryMetatile &n : next) {
            if (n.id == m.id) { existing = &n; break; }
        }
        if (existing) {
            if (existing->pixels != m.pixels) {
                existing->pixels = m.pixels;
                existing->modified = now;
                ++result.updated;
            }
            continue;
        }
        bool merged = false;
        for (const LibraryMetatile &n : next) {
            if (n.pixels == m.pixels) {
                result.merged.insert(m.id, n.id);
                merged = true;
                break;
            }
        }
        if (merged) continue;
        LibraryMetatile added = m;
        if (added.id.isNull()) added.id = QUuid::createUuid();
        added.created = added.modified = now;
        next.append(added);
        ++result.added;
    }
    if (result.added == 0 && result.updated == 0) {
        result.ok = true; // nothing to write
        return result;
    }
    result.ok = commit(next, &result.error);
    return result;
}

bool Library::removeMetatile(const QUuid &id, QString *error) {
    if (!checkWritable(error)) return false;
    QVector<LibraryMetatile> next = m_metatiles;
    for (int i = 0; i < next.size(); ++i) {
        if (next[i].id == id) {
            next.removeAt(i);
            return commit(next, error);
        }
    }
    if (error) *error = tr("That metatile is no longer in the library.");
    return false;
}

bool Library::commit(const QVector<LibraryMetatile> &next, QString *error) {
    if (!writeFile(next, error)) {
        return false;
    }
    m_metatiles = next;
    emit changed();
    return true;
}

// ---------------------------------------------------------------------------
// File I/O

bool Library::writeFile(const QVector<LibraryMetatile> &metatiles, QString *error) const {
    QJsonArray metatilesJson;
    for (const LibraryMetatile &m : metatiles) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), m.id.toString());
        o.insert(QStringLiteral("pixels"), encodeLayer(m.pixels));
        o.insert(QStringLiteral("created"), timeToString(m.created));
        o.insert(QStringLiteral("modified"), timeToString(m.modified));
        metatilesJson.append(o);
    }

    QJsonObject root;
    root.insert(QStringLiteral("format"), kFormatName);
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("metatiles"), metatilesJson);
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);

    const QFileInfo info(m_filePath);
    if (!QDir().mkpath(info.absolutePath())) {
        if (error) *error = tr("Could not create the folder \"%1\".").arg(QDir::toNativeSeparators(info.absolutePath()));
        return false;
    }

    // Keep two poryset windows from writing at the same time.
    QLockFile lock(m_filePath + QStringLiteral(".lock"));
    if (!lock.tryLock(2000)) {
        if (error) *error = tr("The library is being saved by another poryset window. Try again.");
        return false;
    }

    // Keep the previous version as library.json.bak.
    if (QFile::exists(m_filePath)) {
        const QString backup = m_filePath + QStringLiteral(".bak");
        QFile::remove(backup);
        QFile::copy(m_filePath, backup);
    }

    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        if (error) *error = tr("Could not write \"%1\": %2").arg(QDir::toNativeSeparators(m_filePath), file.errorString());
        return false;
    }
    return true;
}

Library::LoadStatus Library::load() {
    m_metatiles.clear();
    m_loadWarnings.clear();
    m_readOnly = false;

    QFile file(m_filePath);
    if (!file.exists()) {
        emit changed();
        return LoadStatus::Missing;
    }

    auto markCorrupt = [this](const QString &reason) {
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        const QString moved = m_filePath + QStringLiteral(".corrupt-") + stamp;
        if (QFile::rename(m_filePath, moved)) {
            m_loadWarnings << tr("The library file couldn't be read (%1). It was moved to \"%2\" and an empty "
                                 "library was started.").arg(reason, QDir::toNativeSeparators(moved));
        } else {
            m_loadWarnings << tr("The library file couldn't be read (%1), and it couldn't be moved aside. "
                                 "The library is read-only until the file is fixed or removed.").arg(reason);
            m_readOnly = true;
        }
        emit changed();
        return LoadStatus::Corrupt;
    };

    if (!file.open(QIODevice::ReadOnly)) {
        m_loadWarnings << tr("The library file couldn't be opened: %1. The library is read-only.").arg(file.errorString());
        m_readOnly = true;
        emit changed();
        return LoadStatus::Corrupt;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        return markCorrupt(parseError.error != QJsonParseError::NoError ? parseError.errorString()
                                                                        : tr("not a JSON object"));
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("format")).toString() != kFormatName || !root.value(QStringLiteral("version")).isDouble()) {
        return markCorrupt(tr("not a poryset library"));
    }

    LoadStatus status = LoadStatus::Loaded;
    const int version = root.value(QStringLiteral("version")).toInt();
    if (version > kFormatVersion) {
        m_readOnly = true;
        status = LoadStatus::NewerVersion;
        m_loadWarnings << tr("The library was saved by a newer version of poryset (format %1). It is shown "
                             "read-only so it isn't overwritten.").arg(version);
    }

    // Metatiles
    const QJsonArray metatilesJson = root.value(QStringLiteral("metatiles")).toArray();
    int index = 0;
    for (const QJsonValue &value : metatilesJson) {
        ++index;
        const QJsonObject o = value.toObject();
        LibraryMetatile m;
        m.id = QUuid::fromString(o.value(QStringLiteral("id")).toString());
        bool ok = !m.id.isNull() && !metatile(m.id);
        m.pixels = LayerBlock{};
        ok = ok && decodeLayer(o.value(QStringLiteral("pixels")).toString(), m.pixels);
        if (!ok) {
            m_loadWarnings << tr("Metatile #%1 in the library is damaged and was skipped.").arg(index);
            continue;
        }
        m.created = timeFromJson(o.value(QStringLiteral("created")));
        m.modified = timeFromJson(o.value(QStringLiteral("modified")));
        m_metatiles.append(m);
    }

    emit changed();
    return status;
}

} // namespace poryset
