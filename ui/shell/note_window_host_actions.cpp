#include "shell/note_window_host.h"

#include <utility>

namespace gn::shell {

void NoteWindowHost::applyChromeEvent(const ui::note::NoteChromeEvent& ev) {
    const auto* note = services_.noteManager->findActive(noteId_);
    if (note == nullptr) return;

    switch (ev.kind) {
        case ui::note::NoteChromeEventKind::None:
            break;
        case ui::note::NoteChromeEventKind::CreateNewNote:
            if (services_.onCreateNewNoteRequested) services_.onCreateNewNoteRequested();
            break;
        case ui::note::NoteChromeEventKind::TogglePin:
            if (services_.noteManager->updateAlwaysOnTop(noteId_, ev.flagValue)) {
                window_.setAlwaysOnTop(ev.flagValue);
                showToast(ev.flagValue ? "已置顶" : "已取消置顶");
                scheduleTimersIfNeeded();
            }
            break;
        case ui::note::NoteChromeEventKind::ChangeTint:
            if (services_.noteManager->updateTint(noteId_, ev.tint)) {
                refreshStyleAndOverlay();
                scheduleTimersIfNeeded();
            }
            break;
        case ui::note::NoteChromeEventKind::ChangeActiveOpacity:
            if (services_.noteManager->updateOpacityOverrides(
                    noteId_, ev.opacityValue, note->inactiveOpacityOverride)) {
                chrome_.syncInitialOpacity(ev.opacityValue);
                window_.setOpacity(ev.opacityValue);
                rebuildOverlay();
                scheduleTimersIfNeeded();
            }
            break;
        case ui::note::NoteChromeEventKind::ChangeInactiveOpacity:
            if (services_.noteManager->updateOpacityOverrides(
                    noteId_, note->activeOpacityOverride, ev.opacityValue)) {
                rebuildOverlay();
                scheduleTimersIfNeeded();
            }
            break;
        case ui::note::NoteChromeEventKind::ToggleFadeWhenInactive: {
            std::string err;
            if (services_.prefsBus != nullptr) {
                (void)services_.prefsBus->mutate(
                    [flag = ev.flagValue](domain::AppSettings& s) { s.fadeWhenInactive = flag; }, err);
            } else {
                auto next = services_.prefs->get();
                next.fadeWhenInactive = ev.flagValue;
                (void)services_.prefs->update(std::move(next), err);
            }
            if (services_.onGlobalSettingsChanged) services_.onGlobalSettingsChanged();
            rebuildOverlay();
            break;
        }
        case ui::note::NoteChromeEventKind::ChangeFontSpec:
            if (services_.noteManager->updateCustomFont(noteId_, ev.fontSpec)) {
                if (auto* surface = window_.textSurface()) {
                    surface->setFont(ev.fontSpec);
                }
                rebuildOverlay();
                scheduleTimersIfNeeded();
            }
            break;
        case ui::note::NoteChromeEventKind::ResetFontToGlobal:
            if (services_.noteManager->updateCustomFont(noteId_, std::nullopt)) {
                if (auto* surface = window_.textSurface()) {
                    surface->setFont(services_.prefs->get().defaultFont);
                }
                rebuildOverlay();
                scheduleTimersIfNeeded();
            }
            break;
        case ui::note::NoteChromeEventKind::ToggleChecklist:
            if (auto* surface = window_.textSurface()) {
                surface->toggleChecklistOnSelection();
            }
            rebuildOverlay();
            scheduleTimersIfNeeded();
            break;
        case ui::note::NoteChromeEventKind::ToggleCodeBlock:
            if (auto* surface = window_.textSurface()) {
                surface->toggleMonospaceOnSelection();
            }
            rebuildOverlay();
            scheduleTimersIfNeeded();
            break;
        case ui::note::NoteChromeEventKind::ToggleDockEdge: {
            const auto displays = services_.screenBounds->queryDisplayLayout();
            if (dock_.isDocked()) {
                const auto expanded = dock_.expandedPhysicalBounds();
                dock_.undock();
                (void)services_.noteManager->updateDockState(noteId_, domain::DockEdge::None, false, 0);
                applyCapsuleModeIfChanged(true);
                window_.setBoundsPhysical(expanded);
                showToast("已取消贴边");
            } else {
                const auto curBounds = window_.boundsPhysical();
                if (dock_.dockToEdge(domain::DockEdge::Right, curBounds, displays, services_.prefs->get())) {
                    (void)services_.noteManager->updateDockState(
                        noteId_, dock_.edge(), true, dock_.offsetPx());
                    applyCapsuleModeIfChanged(true);
                    ensureAnimationLoopIfNeeded();
                }
            }
            scheduleTimersIfNeeded();
            break;
        }
        case ui::note::NoteChromeEventKind::ArchiveNote:
            if (services_.onArchiveRequested) {
                services_.onArchiveRequested(noteId_);
            }
            break;
        case ui::note::NoteChromeEventKind::RequestBlur:
            window_.blurFocus();
            break;
        case ui::note::NoteChromeEventKind::ContextUndo:
            if (auto* s = window_.textSurface()) s->undo();
            rebuildOverlay();
            break;
        case ui::note::NoteChromeEventKind::ContextRedo:
            if (auto* s = window_.textSurface()) s->redo();
            rebuildOverlay();
            break;
        case ui::note::NoteChromeEventKind::ContextCut:
            if (auto* s = window_.textSurface()) s->cut();
            rebuildOverlay();
            break;
        case ui::note::NoteChromeEventKind::ContextCopy:
            if (auto* s = window_.textSurface()) s->copy();
            rebuildOverlay();
            break;
        case ui::note::NoteChromeEventKind::ContextPaste:
            if (auto* s = window_.textSurface()) s->paste();
            rebuildOverlay();
            break;
        case ui::note::NoteChromeEventKind::ContextSelectAll:
            if (auto* s = window_.textSurface()) s->selectAll();
            rebuildOverlay();
            break;
    }
}

} // namespace gn::shell
