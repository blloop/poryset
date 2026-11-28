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
    for (const LibraryMetatile &m : m_state.metatiles) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

const LibraryPrefab *Library::prefab(const QUuid &id) const {
    for (const LibraryPrefab &p : m_state.prefabs) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

QVector<QUuid> Library::prefabsUsingMetatile(const QUuid &metatileId) const {
    QVector<QUuid> result;
    for (const LibraryPrefab &p : m_state.prefabs) {
        for (const auto &cell : p.cells) {
            if (cell && *cell == metatileId) {
                result.append(p.id);
                break;
            }
        }
    }
    return result;
}

LayerGrid Library::prefabGrid(const LibraryPrefab &prefab) const {
    LayerGrid grid(prefab.width, prefab.height);
    for (int i = 0; i < prefab.cells.size() && i < prefab.width * prefab.height; ++i) {
        if (!prefab.cells[i]) continue;
        if (const LibraryMetatile *m = metatile(*prefab.cells[i])) {
            grid.block(i % prefab.width, i / prefab.width) = m->pixels;
        }
    }
    return grid;
}

QString Library::validatePrefabName(const QString &name, const QUuid &ignoreId) const {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        return tr("Enter a name.");
    }
    if (trimmed.size() > kPrefabMaxNameLength) {
        return tr("Names can be at most %1 characters.").arg(kPrefabMaxNameLength);
    }
    for (const LibraryPrefab &p : m_state.prefabs) {
        if (p.id != ignoreId && p.name.compare(trimmed, Qt::CaseInsensitive) == 0) {
            return tr("A prefab named \"%1\" already exists.").arg(p.name);
        }
    }
    return QString();
}

QString Library::validatePrefab(const LibraryPrefab &prefab, const State &state) const {
    if (prefab.width < 1 || prefab.width > kPrefabMaxWidth
        || prefab.height < 1 || prefab.height > kPrefabMaxHeight) {
        return tr("Prefabs must be 1-%1 metatiles wide and 1-%2 tall.").arg(kPrefabMaxWidth).arg(kPrefabMaxHeight);
    }
    if (prefab.cells.size() != prefab.width * prefab.height) {
        return tr("The prefab's cell list doesn't match its size.");
    }
    for (const auto &cell : prefab.cells) {
        if (!cell) continue;
        bool found = false;
        for (const LibraryMetatile &m : state.metatiles) {
            if (m.id == *cell) { found = true; break; }
        }
        if (!found) {
            return tr("The prefab refers to a metatile that isn't in the library.");
        }
    }
    return QString();
}

QString Library::uniqueCopyName(const QString &name) const {
    const QString base = tr("%1 copy").arg(name);
    if (validatePrefabName(base).isEmpty()) {
        return base;
    }
    for (int n = 2;; ++n) {
        const QString candidate = QStringLiteral("%1 %2").arg(base).arg(n);
        if (validatePrefabName(candidate).isEmpty()) {
            return candidate;
        }
    }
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

std::optional<QUuid> Library::addPrefab(LibraryPrefab prefab, QString *error) {
    if (!checkWritable(error)) return std::nullopt;
    const QString nameProblem = validatePrefabName(prefab.name);
    if (!nameProblem.isEmpty()) {
        if (error) *error = nameProblem;
        return std::nullopt;
    }
    prefab.name = prefab.name.trimmed();
    if (prefab.cells.isEmpty()) {
        prefab.cells.resize(prefab.width * prefab.height);
    }
    const QString problem = validatePrefab(prefab, m_state);
    if (!problem.isEmpty()) {
        if (error) *error = problem;
        return std::nullopt;
    }
    if (prefab.id.isNull()) prefab.id = QUuid::createUuid();
    prefab.created = prefab.modified = nowUtc();

    State next = m_state;
    next.prefabs.append(prefab);
    if (!commit(next, error)) return std::nullopt;
    return prefab.id;
}

bool Library::updatePrefab(const LibraryPrefab &prefab, QString *error) {
    if (!checkWritable(error)) return false;
    State next = m_state;
    for (LibraryPrefab &p : next.prefabs) {
        if (p.id != prefab.id) continue;
        const QString nameProblem = validatePrefabName(prefab.name, prefab.id);
        if (!nameProblem.isEmpty()) {
            if (error) *error = nameProblem;
            return false;
        }
        const QString problem = validatePrefab(prefab, next);
        if (!problem.isEmpty()) {
            if (error) *error = problem;
            return false;
        }
        const QDateTime created = p.created;
        p = prefab;
        p.name = prefab.name.trimmed();
        p.created = created;
        p.modified = nowUtc();
        return commit(next, error);
    }
    if (error) *error = tr("That prefab is no longer in the library.");
    return false;
}

bool Library::renamePrefab(const QUuid &id, const QString &newName, QString *error) {
    const LibraryPrefab *existing = prefab(id);
    if (!existing) {
        if (error) *error = tr("That prefab is no longer in the library.");
        return false;
    }
    LibraryPrefab updated = *existing;
    updated.name = newName;
    return updatePrefab(updated, error);
}

std::optional<QUuid> Library::duplicatePrefab(const QUuid &id, QString *error) {
    const LibraryPrefab *existing = prefab(id);
    if (!existing) {
        if (error) *error = tr("That prefab is no longer in the library.");
        return std::nullopt;
    }
    LibraryPrefab copy = *existing;
    copy.id = QUuid();
    copy.name = uniqueCopyName(existing->name);
    return addPrefab(copy, error);
}

bool Library::removePrefab(const QUuid &id, QString *error) {
    if (!checkWritable(error)) return false;
    State next = m_state;
    for (int i = 0; i < next.prefabs.size(); ++i) {
        if (next.prefabs[i].id == id) {
            next.prefabs.removeAt(i); // metatiles are kept
            return commit(next, error);
        }
    }
    if (error) *error = tr("That prefab is no longer in the library.");
    return false;
}

bool Library::removeMetatile(const QUuid &id, QString *error) {
    if (!checkWritable(error)) return false;
    const QVector<QUuid> users = prefabsUsingMetatile(id);
    if (!users.isEmpty()) {
        QStringList names;
        for (const QUuid &u : users) {
            if (const LibraryPrefab *p = prefab(u)) names << QStringLiteral("\"%1\"").arg(p->name);
        }
        if (error) {
            *error = tr("This metatile can't be deleted because it is used by: %1. "
                        "Remove it from those prefabs first.").arg(names.join(QStringLiteral(", ")));
        }
        return false;
    }
    State next = m_state;
    for (int i = 0; i < next.metatiles.size(); ++i) {
        if (next.metatiles[i].id == id) {
            next.metatiles.removeAt(i);
            return commit(next, error);
        }
    }
    if (error) *error = tr("That metatile is no longer in the library.");
    return false;
}

std::optional<QUuid> Library::findMetatile(const LayerBlock &pixels) const {
    for (const LibraryMetatile &m : m_state.metatiles) {
        if (m.pixels == pixels) return m.id;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Saving drafts

Library::CellPlan Library::planPrefabCells(const DraftSave &draft, SharedEditPolicy policy) const {
    CellPlan plan;
    const int w = draft.grid.widthMetatiles();
    const int n = w * draft.grid.heightMetatiles();
    plan.keep.resize(n);
    if (draft.originalCells.size() != n) {
        return plan; // a new prefab: nothing to keep or update
    }
    auto cell = [&](int i) -> const LayerBlock & { return draft.grid.block(i % w, i / w); };

    // Group the cells by the metatile they referenced when the draft was loaded.
    QVector<QUuid> order;
    QHash<QUuid, QVector<int>> groups;
    for (int i = 0; i < n; ++i) {
        const auto &orig = draft.originalCells[i];
        if (!orig || !metatile(*orig)) continue;
        if (!groups.contains(*orig)) order.append(*orig);
        groups[*orig].append(i);
    }

    for (const QUuid &id : order) {
        const LayerBlock &old = metatile(id)->pixels;
        const QVector<int> &cells = groups[id];
        bool allSame = true;
        for (int i : cells) {
            if (cell(i) != cell(cells.first())) { allSame = false; break; }
        }
        const LayerBlock &first = cell(cells.first());

        if (allSame && first == old) {
            for (int i : cells) plan.keep[i] = id; // unchanged
            continue;
        }
        if (allSame && !isBlockEmpty(first)) {
            // Every cell using this metatile changed the same way: update it in place,
            // unless other prefabs use it and the user chose to leave them alone.
            QStringList others;
            for (const LibraryPrefab &p : m_state.prefabs) {
                if (p.id == draft.id) continue;
                for (const auto &c : p.cells) {
                    if (c && *c == id) { others << p.name; break; }
                }
            }
            const bool standalone = metatile(id)->standalone;
            const bool sharedUse = !others.isEmpty() || standalone;
            if (sharedUse) {
                plan.shared.append({ id, others, standalone });
            }
            if (!sharedUse || policy == SharedEditPolicy::UpdateEverywhere) {
                plan.inPlace.insert(id, first);
                for (int i : cells) plan.keep[i] = id;
            }
            continue;
        }
        // The cells diverged (or were all cleared): unchanged cells keep the
        // metatile, the others get their own. The shared metatile is left alone.
        for (int i : cells) {
            if (cell(i) == old) plan.keep[i] = id;
        }
    }
    return plan;
}

QVector<SharedMetatileChange> Library::sharedChanges(const DraftSave &draft) const {
    if (draft.kind != DraftSave::Kind::Prefab) {
        return {}; // editing a metatile directly always updates it everywhere
    }
    return planPrefabCells(draft, SharedEditPolicy::OnlyThisPrefab).shared;
}

DraftSaveResult Library::saveDraft(const DraftSave &draft, SharedEditPolicy policy) {
    DraftSaveResult result;
    if (!checkWritable(&result.error)) return result;

    const QDateTime now = nowUtc();
    State next = m_state;
    auto findIn = [&next](const LayerBlock &pixels) -> std::optional<QUuid> {
        for (const LibraryMetatile &m : next.metatiles) {
            if (m.pixels == pixels) return m.id;
        }
        return std::nullopt;
    };

    // ---- A single metatile ----
    if (draft.kind == DraftSave::Kind::Metatile) {
        if (draft.grid.widthMetatiles() != 1 || draft.grid.heightMetatiles() != 1) {
            result.error = tr("A metatile must be 1×1.");
            return result;
        }
        const LayerBlock &pixels = draft.grid.block(0, 0);
        if (isBlockEmpty(pixels)) {
            result.error = tr("This metatile is completely transparent. Paint something before saving it.");
            return result;
        }
        if (draft.id.isNull()) {
            if (const std::optional<QUuid> existing = findIn(pixels)) {
                result.ok = true;
                result.id = *existing;
                result.matchedExisting = true; // no new metatile
                // The user asked for this metatile on its own, so protect it from
                // being changed silently through a prefab.
                for (LibraryMetatile &m : next.metatiles) {
                    if (m.id == *existing && !m.standalone) {
                        m.standalone = true;
                        result.ok = commit(next, &result.error);
                    }
                }
                return result;
            }
            LibraryMetatile m;
            m.id = QUuid::createUuid();
            m.pixels = pixels;
            m.standalone = true;
            m.created = m.modified = now;
            next.metatiles.append(m);
            result.id = m.id;
            result.createdMetatiles = 1;
        } else {
            LibraryMetatile *target = nullptr;
            for (LibraryMetatile &m : next.metatiles) {
                if (m.id == draft.id) { target = &m; break; }
            }
            if (!target) {
                result.error = tr("That metatile is no longer in the library.");
                return result;
            }
            result.id = draft.id;
            if (target->pixels == pixels) {
                result.ok = true; // unchanged
                return result;
            }
            target->pixels = pixels; // updates it everywhere it's used
            target->modified = now;
            result.updatedMetatiles = 1;
        }
        result.ok = commit(next, &result.error);
        return result;
    }

    // ---- A prefab ----
    const QString nameProblem = validatePrefabName(draft.name, draft.id);
    if (!nameProblem.isEmpty()) {
        result.error = nameProblem;
        return result;
    }
    const int w = draft.grid.widthMetatiles(), h = draft.grid.heightMetatiles();
    if (w < 1 || w > kPrefabMaxWidth || h < 1 || h > kPrefabMaxHeight) {
        result.error = tr("Prefabs must be 1-%1 metatiles wide and 1-%2 tall.").arg(kPrefabMaxWidth).arg(kPrefabMaxHeight);
        return result;
    }

    const CellPlan plan = planPrefabCells(draft, policy);
    for (auto it = plan.inPlace.cbegin(); it != plan.inPlace.cend(); ++it) {
        for (LibraryMetatile &m : next.metatiles) {
            if (m.id == it.key()) {
                m.pixels = it.value();
                m.modified = now;
                ++result.updatedMetatiles;
            }
        }
    }

    QVector<std::optional<QUuid>> cells(w * h);
    for (int i = 0; i < w * h; ++i) {
        if (plan.keep[i]) {
            cells[i] = plan.keep[i];
            continue;
        }
        const LayerBlock &pixels = draft.grid.block(i % w, i / w);
        if (isBlockEmpty(pixels)) {
            continue; // empty cell
        }
        if (const std::optional<QUuid> existing = findIn(pixels)) {
            cells[i] = existing; // reuse identical pixels (also within this prefab)
            continue;
        }
        LibraryMetatile m;
        m.id = QUuid::createUuid();
        m.pixels = pixels;
        m.created = m.modified = now;
        next.metatiles.append(m);
        cells[i] = m.id;
        ++result.createdMetatiles;
    }

    LibraryPrefab prefab;
    bool found = false;
    if (!draft.id.isNull()) {
        for (LibraryPrefab &p : next.prefabs) {
            if (p.id == draft.id) {
                p.name = draft.name.trimmed();
                p.width = w;
                p.height = h;
                p.cells = cells;
                p.modified = now;
                prefab = p;
                found = true;
                break;
            }
        }
        if (!found) {
            result.error = tr("That prefab is no longer in the library.");
            return result;
        }
    } else {
        prefab.id = QUuid::createUuid();
        prefab.name = draft.name.trimmed();
        prefab.width = w;
        prefab.height = h;
        prefab.cells = cells;
        prefab.created = prefab.modified = now;
        next.prefabs.append(prefab);
    }
    const QString problem = validatePrefab(prefab, next);
    if (!problem.isEmpty()) {
        result.error = problem;
        return result;
    }
    result.id = prefab.id;
    result.ok = commit(next, &result.error);
    return result;
}

bool Library::commit(const State &next, QString *error) {
    if (!writeFile(next, error)) {
        return false;
    }
    m_state = next;
    emit changed();
    return true;
}

// ---------------------------------------------------------------------------
// File I/O

bool Library::writeFile(const State &state, QString *error) const {
    QJsonArray metatilesJson;
    for (const LibraryMetatile &m : state.metatiles) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), m.id.toString());
        o.insert(QStringLiteral("pixels"), encodeLayer(m.pixels));
        if (m.standalone) {
            o.insert(QStringLiteral("standalone"), true);
        }
        o.insert(QStringLiteral("created"), timeToString(m.created));
        o.insert(QStringLiteral("modified"), timeToString(m.modified));
        metatilesJson.append(o);
    }

    QJsonArray prefabsJson;
    for (const LibraryPrefab &p : state.prefabs) {
        QJsonArray cells;
        for (const auto &cell : p.cells) {
            cells.append(cell ? QJsonValue(cell->toString()) : QJsonValue(QJsonValue::Null));
        }
        QJsonObject o;
        o.insert(QStringLiteral("id"), p.id.toString());
        o.insert(QStringLiteral("name"), p.name);
        o.insert(QStringLiteral("width"), p.width);
        o.insert(QStringLiteral("height"), p.height);
        o.insert(QStringLiteral("cells"), cells);
        o.insert(QStringLiteral("created"), timeToString(p.created));
        o.insert(QStringLiteral("modified"), timeToString(p.modified));
        prefabsJson.append(o);
    }

    QJsonObject root;
    root.insert(QStringLiteral("format"), kFormatName);
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("metatiles"), metatilesJson);
    root.insert(QStringLiteral("prefabs"), prefabsJson);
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
    m_state = State();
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
        m.standalone = o.value(QStringLiteral("standalone")).toBool(false);
        m.created = timeFromJson(o.value(QStringLiteral("created")));
        m.modified = timeFromJson(o.value(QStringLiteral("modified")));
        m_state.metatiles.append(m);
    }

    // Prefabs
    const QJsonArray prefabsJson = root.value(QStringLiteral("prefabs")).toArray();
    index = 0;
    for (const QJsonValue &value : prefabsJson) {
        ++index;
        const QJsonObject o = value.toObject();
        LibraryPrefab p;
        p.id = QUuid::fromString(o.value(QStringLiteral("id")).toString());
        p.name = o.value(QStringLiteral("name")).toString().trimmed();
        p.width = o.value(QStringLiteral("width")).toInt();
        p.height = o.value(QStringLiteral("height")).toInt();
        const QJsonArray cells = o.value(QStringLiteral("cells")).toArray();
        const bool shapeOk = !p.id.isNull() && !prefab(p.id) && !p.name.isEmpty()
            && p.width >= 1 && p.width <= kPrefabMaxWidth
            && p.height >= 1 && p.height <= kPrefabMaxHeight
            && cells.size() == p.width * p.height;
        if (!shapeOk) {
            m_loadWarnings << tr("Prefab #%1 (\"%2\") in the library is damaged and was skipped.")
                                  .arg(index).arg(p.name);
            continue;
        }
        int missing = 0;
        for (const QJsonValue &cell : cells) {
            if (cell.isNull()) {
                p.cells.append(std::nullopt);
                continue;
            }
            const QUuid id = QUuid::fromString(cell.toString());
            if (id.isNull() || !metatile(id)) {
                ++missing;
                p.cells.append(std::nullopt);
            } else {
                p.cells.append(id);
            }
        }
        if (missing) {
            m_loadWarnings << tr("Prefab \"%1\" refers to %n missing metatile(s); those cells are empty.",
                                 nullptr, missing).arg(p.name);
        }
        p.created = timeFromJson(o.value(QStringLiteral("created")));
        p.modified = timeFromJson(o.value(QStringLiteral("modified")));
        m_state.prefabs.append(p);
    }

    emit changed();
    return status;
}

} // namespace poryset
