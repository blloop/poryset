#include "ui/tilesetsession.h"

#include <QUndoCommand>
#include <QUndoStack>

using namespace poryset;

namespace {

// One placement or removal: a list of cell-layer changes, undone as one step.
class MapChangeCommand : public QUndoCommand {
public:
    MapChangeCommand(TilesetSession *session, QVector<EntryChange> changes, const QString &text)
        : QUndoCommand(text), m_session(session), m_changes(std::move(changes)) {}
    void undo() override { m_session->applyChanges(m_changes, true); }
    void redo() override { m_session->applyChanges(m_changes, false); }

private:
    TilesetSession *m_session;
    QVector<EntryChange> m_changes;
};

// Resize: swaps the whole map (rows removed when shrinking come back on undo).
class ResizeCommand : public QUndoCommand {
public:
    ResizeCommand(TilesetSession *session, TilesetMap before, TilesetMap after, const QString &text)
        : QUndoCommand(text), m_session(session), m_before(std::move(before)), m_after(std::move(after)) {}
    void undo() override { m_session->replaceMap(m_before); }
    void redo() override { m_session->replaceMap(m_after); }

private:
    TilesetSession *m_session;
    TilesetMap m_before;
    TilesetMap m_after;
};

QString shortId(const QUuid &id) {
    return id.toString(QUuid::WithoutBraces).left(8);
}

} // namespace

TilesetSession::TilesetSession(Library *library, QObject *parent)
    : QObject(parent),
      m_library(library),
      m_undoStack(new QUndoStack(this)) {
    connect(m_undoStack, &QUndoStack::cleanChanged, this, [this] { emit modifiedChanged(isModified()); });
    // Library edits show up straight away wherever the item is placed.
    connect(m_library, &Library::changed, this, [this] {
        if (isOpen()) reresolve();
    });
}

void TilesetSession::open(const QString &name, const QString &folderPath, const MetatileGrid &pngPixels) {
    m_name = name;
    m_folderPath = folderPath;
    m_map = TilesetMap::fromGrid(pngPixels);
    m_readOnly = false;
    m_readOnlyReason.clear();
    m_forceModified = false;
    m_undoStack->clear();
    reresolve();
    emit modifiedChanged(false);
}

void TilesetSession::open(const TilesetFile::LoadResult &loaded) {
    m_name = loaded.name;
    m_folderPath = loaded.folderPath;
    m_map = loaded.map;
    m_readOnly = loaded.readOnly;
    m_readOnlyReason = loaded.readOnlyReason;
    m_forceModified = loaded.report.changedAnything();
    m_undoStack->clear();
    reresolve();
    emit modifiedChanged(isModified());
}

void TilesetSession::setForceModified(bool on) {
    if (m_forceModified == on) return;
    const bool before = isModified();
    m_forceModified = on;
    if (isModified() != before) emit modifiedChanged(isModified());
}

bool TilesetSession::save(QString *error) {
    if (!isOpen()) return false;
    if (m_readOnly) {
        if (error) *error = tr("This tileset was opened read-only (%1). Use Save As to save it somewhere else.").arg(m_readOnlyReason);
        return false;
    }
    const TilesetFile::SaveResult result = TilesetFile::save(m_folderPath, m_map, *m_library);
    if (!result.ok) {
        if (error) *error = result.error;
        return false;
    }
    m_map.rememberResolved(result.written);
    m_forceModified = false;
    reresolve(); // link states are up to date now: markers and banners clear
    m_undoStack->setClean();
    emit modifiedChanged(false);
    return true;
}

bool TilesetSession::saveAs(const QString &folderPath, const QString &name, QString *error) {
    if (!isOpen()) return false;
    const TilesetFile::SaveResult result = TilesetFile::save(folderPath, m_map, *m_library);
    if (!result.ok) {
        if (error) *error = result.error;
        return false;
    }
    m_folderPath = folderPath;
    m_name = name;
    m_readOnly = false;
    m_readOnlyReason.clear();
    m_map.rememberResolved(result.written);
    m_forceModified = false;
    reresolve(); // link states are up to date now: markers and banners clear
    m_undoStack->setClean();
    emit modifiedChanged(false);
    return true;
}

bool TilesetSession::resize(int heightPx) {
    if (!isOpen() || heightPx % (kMetatileDim * 4) != 0 || heightPx < 64) return false;
    const int rows = heightPx / kMetatileDim;
    if (rows == m_map.heightMetatiles()) return false;
    m_undoStack->push(new ResizeCommand(this, m_map, m_map.resized(rows),
                                        tr("Resize to %1 px").arg(heightPx)));
    return true;
}

void TilesetSession::replaceMap(const TilesetMap &map) {
    m_map = map;
    reresolve();
}

void TilesetSession::close() {
    m_name.clear();
    m_folderPath.clear();
    m_map = TilesetMap();
    m_resolved = MetatileGrid();
    m_readOnly = false;
    m_readOnlyReason.clear();
    m_forceModified = false;
    m_undoStack->clear();
    emit contentChanged();
    emit modifiedChanged(false);
}

bool TilesetSession::isModified() const {
    return isOpen() && (m_forceModified || !m_undoStack->isClean());
}

void TilesetSession::reresolve() {
    m_resolved = m_map.resolveAll(*m_library);
    m_stats = LinkStats();
    for (int cy = 0; cy < m_map.heightMetatiles(); ++cy) {
        for (int cx = 0; cx < m_map.widthMetatiles(); ++cx) {
            for (Layer layer : kAllLayers) {
                switch (m_map.linkState(cx, cy, layer, *m_library)) {
                case LinkState::OutOfDate:        ++m_stats.outOfDate; break;
                case LinkState::ExternallyEdited: ++m_stats.externallyEdited; break;
                case LinkState::Detached:         ++m_stats.detached; break;
                default: break;
                }
            }
        }
    }
    // Out-of-date cells mean the PNGs on disk don't match: the tileset needs saving.
    if (m_stats.outOfDate > 0) {
        setForceModified(true);
    }
    emit contentChanged();
}

LinkState TilesetSession::linkState(int cx, int cy, Layer layer) const {
    if (!m_map.containsCell(cx, cy)) return LinkState::None;
    return m_map.linkState(cx, cy, layer, *m_library);
}

void TilesetSession::keepExternalEdits() {
    QVector<EntryChange> changes;
    for (int cy = 0; cy < m_map.heightMetatiles(); ++cy) {
        for (int cx = 0; cx < m_map.widthMetatiles(); ++cx) {
            for (Layer layer : kAllLayers) {
                if (m_map.linkState(cx, cy, layer, *m_library) != LinkState::ExternallyEdited) continue;
                const MapEntry &e = m_map.entry(cx, cy, layer);
                // A link's last-known pixels are what the PNG had when the tileset was opened.
                const MapEntry after = isBlockEmpty(e.raw) ? MapEntry::empty() : MapEntry::rawBlock(e.raw);
                changes.append({ cx, cy, layer, e, after });
            }
        }
    }
    if (!changes.isEmpty()) {
        m_undoStack->push(new MapChangeCommand(this, changes, tr("Keep external edits")));
    }
}

void TilesetSession::useLibraryVersion() {
    for (int cy = 0; cy < m_map.heightMetatiles(); ++cy) {
        for (int cx = 0; cx < m_map.widthMetatiles(); ++cx) {
            for (Layer layer : kAllLayers) {
                if (m_map.linkState(cx, cy, layer, *m_library) == LinkState::ExternallyEdited) {
                    m_map.acceptPngAsSaved(cx, cy, layer);
                }
            }
        }
    }
    reresolve(); // they now show as out of date
}

void TilesetSession::applyChanges(const QVector<EntryChange> &changes, bool undo) {
    m_map.apply(changes, undo);
    reresolve();
}

QSize TilesetSession::itemSize(DraftSave::Kind kind, const QUuid &id) const {
    if (kind == DraftSave::Kind::Metatile) {
        return m_library->metatile(id) ? QSize(1, 1) : QSize();
    }
    const LibraryPrefab *p = m_library->prefab(id);
    return p ? QSize(p->width, p->height) : QSize();
}

LayerGrid TilesetSession::itemPixels(DraftSave::Kind kind, const QUuid &id) const {
    if (kind == DraftSave::Kind::Metatile) {
        LayerGrid grid(1, 1);
        if (const LibraryMetatile *m = m_library->metatile(id)) {
            grid.block(0, 0) = m->pixels;
        }
        return grid;
    }
    const LibraryPrefab *p = m_library->prefab(id);
    return p ? m_library->prefabGrid(*p) : LayerGrid();
}

bool TilesetSession::place(int cx, int cy, Layer layer, DraftSave::Kind kind, const QUuid &id) {
    const QSize size = itemSize(kind, id);
    if (!isOpen() || !size.isValid() || !m_map.fits(cx, cy, size.width(), size.height())) {
        return false;
    }
    const int instance = m_map.takeInstance();
    const QVector<EntryChange> changes = m_map.planPlace(cx, cy, layer, kind, id, size.width(), size.height(), instance);
    if (changes.isEmpty()) return false;
    const QString what = kind == DraftSave::Kind::Metatile ? tr("metatile") : tr("\"%1\"").arg(m_library->prefab(id)->name);
    m_undoStack->push(new MapChangeCommand(this, changes, tr("Place %1 on %2").arg(what, layerName(layer))));
    return true;
}

bool TilesetSession::removePlacementAt(int cx, int cy, Layer layer) {
    if (!isOpen()) return false;
    const QVector<EntryChange> changes = m_map.planRemoveInstance(cx, cy, layer);
    if (changes.isEmpty()) return false;
    m_undoStack->push(new MapChangeCommand(this, changes, tr("Remove placement from %1").arg(layerName(layer))));
    return true;
}

bool TilesetSession::clearCellLayer(int cx, int cy, Layer layer) {
    if (!isOpen()) return false;
    const QVector<EntryChange> changes = m_map.planClear(cx, cy, layer);
    if (changes.isEmpty()) return false;
    m_undoStack->push(new MapChangeCommand(this, changes, tr("Clear cell on %1").arg(layerName(layer))));
    return true;
}

QString TilesetSession::describe(int cx, int cy, Layer layer) const {
    if (!m_map.containsCell(cx, cy)) return QString();
    QString suffix;
    switch (linkState(cx, cy, layer)) {
    case LinkState::OutOfDate:        suffix = tr(" — out of date"); break;
    case LinkState::ExternallyEdited: suffix = tr(" — edited outside poryset"); break;
    case LinkState::Detached:         suffix = tr(" — deleted from library"); break;
    default: break;
    }
    const MapEntry &e = m_map.entry(cx, cy, layer);
    switch (e.type) {
    case MapEntry::Type::Empty:
        return tr("Empty");
    case MapEntry::Type::Raw:
        return tr("Raw");
    case MapEntry::Type::Metatile:
        return (m_library->metatile(e.ref) ? tr("Metatile %1 #%2").arg(shortId(e.ref)).arg(e.instance)
                                           : tr("Missing metatile #%1").arg(e.instance)) + suffix;
    case MapEntry::Type::Prefab:
        if (const LibraryPrefab *p = m_library->prefab(e.ref)) {
            return tr("Prefab \"%1\" (%2,%3) #%4").arg(p->name).arg(e.dx).arg(e.dy).arg(e.instance) + suffix;
        }
        return tr("Missing prefab #%1").arg(e.instance) + suffix;
    }
    return QString();
}
