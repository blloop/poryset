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

} // namespace

TilesetSession::TilesetSession(Library *library, QObject *parent)
    : QObject(parent),
      m_library(library),
      m_undoStack(new QUndoStack(this)) {
    connect(m_undoStack, &QUndoStack::cleanChanged, this, [this] { emit modifiedChanged(isModified()); });
}

void TilesetSession::open(const QString &name, const QString &folderPath, const MetatileGrid &pngPixels) {
    m_name = name;
    m_folderPath = folderPath;
    m_map = TilesetMap::fromGrid(pngPixels);
    m_forceModified = false;
    m_undoStack->clear();
    refreshPixels();
    emit modifiedChanged(false);
}

void TilesetSession::open(const TilesetFile::LoadResult &loaded) {
    m_name = loaded.name;
    m_folderPath = loaded.folderPath;
    m_map = loaded.map;
    m_forceModified = loaded.report.changedAnything();
    m_undoStack->clear();
    refreshPixels();
    emit modifiedChanged(isModified());
}

bool TilesetSession::save(QString *error) {
    if (!isOpen()) return false;
    const TilesetFile::SaveResult result = TilesetFile::save(m_folderPath, m_map);
    if (!result.ok) {
        if (error) *error = result.error;
        return false;
    }
    m_forceModified = false;
    m_undoStack->setClean();
    emit modifiedChanged(false);
    return true;
}

bool TilesetSession::saveAs(const QString &folderPath, const QString &name, QString *error) {
    if (!isOpen()) return false;
    const TilesetFile::SaveResult result = TilesetFile::save(folderPath, m_map);
    if (!result.ok) {
        if (error) *error = result.error;
        return false;
    }
    m_folderPath = folderPath;
    m_name = name;
    m_forceModified = false;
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
    refreshPixels();
}

void TilesetSession::close() {
    m_name.clear();
    m_folderPath.clear();
    m_map = TilesetMap();
    m_pixels = MetatileGrid();
    m_forceModified = false;
    m_undoStack->clear();
    emit contentChanged();
    emit modifiedChanged(false);
}

bool TilesetSession::isModified() const {
    return isOpen() && (m_forceModified || !m_undoStack->isClean());
}

void TilesetSession::refreshPixels() {
    m_pixels = m_map.toGrid();
    emit contentChanged();
}

void TilesetSession::applyChanges(const QVector<EntryChange> &changes, bool undo) {
    m_map.apply(changes, undo);
    refreshPixels();
}

bool TilesetSession::place(int cx, int cy, Layer layer, const MetatileSelection &selection) {
    const LayerGrid pixels = m_library->selectionGrid(selection);
    if (!isOpen() || pixels.isNull() || !m_map.fits(cx, cy, pixels.widthMetatiles(), pixels.heightMetatiles())) {
        return false;
    }
    const QVector<EntryChange> changes = m_map.planPlace(cx, cy, layer, pixels, m_map.takeInstance());
    if (changes.isEmpty()) return false;
    const QString text = (selection.width == 1 && selection.height == 1)
        ? tr("Place metatile on %1").arg(layerName(layer))
        : tr("Place %1×%2 metatiles on %3").arg(selection.width).arg(selection.height).arg(layerName(layer));
    m_undoStack->push(new MapChangeCommand(this, changes, text));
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
