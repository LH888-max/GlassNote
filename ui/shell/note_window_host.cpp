#include "shell/note_window_host.h"

#include "note/note_text_helpers.h"
#include "shell/glass_style_adapter.h"

#include <algorithm>
#include <utility>

namespace gn::shell {

namespace {

constexpr uint32_t kVkEscape = 0x1Bu;
constexpr uint32_t kVkKeyL = 0x4Cu;
constexpr uint32_t kVkKeyN = 0x4Eu;

[[nodiscard]] std::optional<uint64_t> minDue(
    std::optional<uint64_t> a, std::optional<uint64_t> b) noexcept {
    if (!a.has_value()) return b;
    if (!b.has_value()) return a;
    return std::min(*a, *b);
}

} // namespace

NoteWindowHost::NoteWindowHost(std::string noteId, ShellHostServices& services)
    : noteId_(std::move(noteId)),
      services_(services),
      chrome_(*services.clock),
      dock_(*services.clock) {}

NoteWindowHost::~NoteWindowHost() {
    destroy();
}

ui::kit::ThemeTokens NoteWindowHost::currentTokens() const noexcept {
    const auto& settings = services_.prefs->get();
    const auto& sys = services_.sysPrefs->current();
    const bool dark = platform::resolveEffectiveDarkMode(settings.themeMode, sys);
    return ui::kit::defaultThemeTokens(dark);
}

gfx::GlassSurfaceStyle NoteWindowHost::computeStyle(
    std::optional<gfx::BackdropTier> tierOverride) const noexcept {
    const auto* note = services_.noteManager->findActive(noteId_);
    const auto& settings = services_.prefs->get();
    const auto& sys = services_.sysPrefs->current();

    const bool reduceTrans = platform::resolveEffectiveReduceTransparency(
        settings.reduceTransparencyOverride, sys);
    const auto caps = services_.deviceHub->capabilities();
    const auto tier = tierOverride.value_or(gfx::resolveBackdropTier(
        caps.directComposition || caps.hostBackdropBrush,
        caps.hostBackdropBrush,
        reduceTrans,
        sys.highContrastEnabled,
        services_.forceSolidTier3));

    const auto tokens = currentTokens();
    const domain::NoteTint tint = note != nullptr ? note->tint : settings.defaultTint;
    auto style = makeGlassSurfaceStyle(tokens, tint, tier, chrome_.currentSurfaceOpacity());
    if (dock_.isCapsuleVisualMode()) {
        style.cornerRadiusDip = domain::limits::kDockCapsuleCornerRadiusDip;
    }
    return style;
}

bool NoteWindowHost::createAndShow(
    const domain::DisplayLayout& displays,
    bool showInTaskbar,
    bool showNow,
    bool activate,
    std::string& error) {
    const auto* note = services_.noteManager->findActive(noteId_);
    if (note == nullptr) {
        error = "Active note not found for NoteWindowHost";
        return false;
    }

    const auto& settings = services_.prefs->get();
    const auto& sys = services_.sysPrefs->current();
    const bool reduceMotion = platform::resolveEffectiveReduceMotion(
        settings.reduceMotionOverride, sys);
    chrome_.setReduceMotion(reduceMotion);
    dock_.setReduceMotion(reduceMotion);
    chrome_.syncInitialOpacity(domain::effectiveActiveOpacity(*note, settings));

    const domain::RectI expandedPhys =
        platform::ScreenBounds::computeInitialPhysicalBounds(*note, displays);
    if (note->dockEdge != domain::DockEdge::None && settings.dockEnabled) {
        dock_.restoreDockedState(
            note->dockEdge, note->dockOffsetDip, note->dockCollapsed, expandedPhys, displays, settings);
    }

    gfx::GlassWindowConfig cfg{};
    cfg.windowTitle = note->title.empty() ? "GlassNote" : note->title;
    cfg.alwaysOnTop = note->alwaysOnTop;
    cfg.showInTaskbar = showInTaskbar;
    cfg.initialPhysicalBounds = dock_.isDocked() ? dock_.currentPhysicalBounds() : expandedPhys;
    if (dock_.needsCompactWindowMinSize()) {
        cfg.minSizeDip = {domain::limits::kDockCapsuleMinWindowDip, domain::limits::kDockCapsuleMinWindowDip};
    }

    gfx::GlassWindowCallbacks cb{};
    cb.onTextChanged = [this](std::string_view utf8) {
        if (syncingFromCode_) return;
        if (services_.noteManager->updateContent(noteId_, std::string(utf8))) {
            scheduleTimersIfNeeded();
        }
    };
    cb.onBoundsChanged = [this](domain::RectI physBounds, float dpiScale) {
        if (dock_.isDocked()) {
            if (dock_.isExpanded() && !dock_.isAnimating()) {
                const auto freshDisplays = services_.screenBounds->queryDisplayLayout();
                dock_.updateExpandedPhysicalBounds(physBounds, freshDisplays);
                const auto dipSize = platform::ScreenBounds::physicalSizeToDip(
                    {physBounds.width, physBounds.height}, dpiScale);
                if (services_.noteManager->updateBounds(
                        noteId_, {physBounds.x, physBounds.y, dipSize.width, dipSize.height})) {
                    scheduleTimersIfNeeded();
                }
            }
            return;
        }
        const auto dipSize = platform::ScreenBounds::physicalSizeToDip(
            {physBounds.width, physBounds.height}, dpiScale);
        if (services_.noteManager->updateBounds(
                noteId_, {physBounds.x, physBounds.y, dipSize.width, dipSize.height})) {
            scheduleTimersIfNeeded();
        }
    };
    cb.onViewportChanged = [this](int32_t, int32_t, float) {
        rebuildOverlay(false);
    };
    cb.onDragMoveEnded = [this](domain::RectI physBounds, float dpiScale) {
        const auto freshDisplays = services_.screenBounds->queryDisplayLayout();
        const auto& s = services_.prefs->get();
        const bool wasDocked = dock_.isDocked();
        const auto dipSize = platform::ScreenBounds::physicalSizeToDip(
            {physBounds.width, physBounds.height}, dpiScale);
        if (dock_.onDragEnd(physBounds, freshDisplays, s)) {
            (void)services_.noteManager->updateBounds(
                noteId_, {physBounds.x, physBounds.y, dipSize.width, dipSize.height});
            (void)services_.noteManager->updateDockState(
                noteId_, dock_.edge(), true, dock_.offsetPx());
            applyCapsuleModeIfChanged(true);
            ensureAnimationLoopIfNeeded();
            scheduleTimersIfNeeded();
        } else if (wasDocked) {
            (void)services_.noteManager->updateBounds(
                noteId_, {physBounds.x, physBounds.y, dipSize.width, dipSize.height});
            (void)services_.noteManager->updateDockState(noteId_, domain::DockEdge::None, false, 0);
            applyCapsuleModeIfChanged(true);
            scheduleTimersIfNeeded();
        }
    };
    cb.onFocusChanged = [this](bool focused) {
        const auto* n = services_.noteManager->findActive(noteId_);
        if (n == nullptr) return;
        chrome_.onFocusChanged(focused, *n, services_.prefs->get());
        dock_.onFocusChanged(focused);
        window_.setOpacity(chrome_.currentSurfaceOpacity());
        rebuildOverlay();
        ensureAnimationLoopIfNeeded();
        scheduleTimersIfNeeded();
    };
    cb.onHoverChanged = [this](bool hovering) {
        const auto* n = services_.noteManager->findActive(noteId_);
        if (n == nullptr) return;
        chrome_.onHoverChanged(hovering, *n, services_.prefs->get());
        if (hovering) {
            dock_.onPointerEnter();
        } else {
            dock_.onPointerLeave();
        }
        window_.setOpacity(chrome_.currentSurfaceOpacity());
        rebuildOverlay();
        ensureAnimationLoopIfNeeded();
        scheduleTimersIfNeeded();
    };
    cb.onTopBarDoubleClicked = [this]() {
        if (const auto* n = services_.noteManager->findActive(noteId_)) {
            const bool nextTop = !n->alwaysOnTop;
            if (services_.noteManager->updateAlwaysOnTop(noteId_, nextTop)) {
                window_.setAlwaysOnTop(nextTop);
                showToast(nextTop ? "已置顶" : "已取消置顶");
                scheduleTimersIfNeeded();
            }
        }
    };
    cb.onHitTestInteractive = [this](float dipX, float dipY) -> bool {
        if (dock_.isCapsuleVisualMode()) return true;
        return chrome_.hitTestInteractive({dipX, dipY});
    };
    cb.onPointerMove = [this](float dipX, float dipY) -> bool {
        if (dock_.isCapsuleVisualMode()) return true;
        const auto* n = services_.noteManager->findActive(noteId_);
        if (n == nullptr) return false;
        bool visualDirty = false;
        const bool isInteractive = chrome_.hitTestInteractive({dipX, dipY}) || chrome_.isDragging();
        const auto ev = chrome_.onPointerMove({dipX, dipY}, *n, services_.prefs->get(), &visualDirty);
        if (ev.kind != ui::note::NoteChromeEventKind::None) {
            applyChromeEvent(ev);
            return true;
        }
        if (visualDirty) {
            rebuildOverlay();
        }
        return isInteractive;
    };
    cb.onPointerDown = [this](float dipX, float dipY) -> bool {
        if (dock_.isCapsuleVisualMode()) {
            dock_.onPointerEnter();
            scheduleTimersIfNeeded();
            return true;
        }
        const auto* n = services_.noteManager->findActive(noteId_);
        if (n == nullptr) return false;
        const bool consumed = chrome_.hitTestInteractive({dipX, dipY})
            || chrome_.activePopover() != ui::note::NotePopoverKind::None;
        const auto ev = chrome_.onPointerDown({dipX, dipY}, *n, services_.prefs->get());
        if (ev.kind != ui::note::NoteChromeEventKind::None) {
            applyChromeEvent(ev);
            return true;
        }
        if (consumed) {
            rebuildOverlay();
            ensureAnimationLoopIfNeeded();
            scheduleTimersIfNeeded();
            return true;
        }
        return false;
    };
    cb.onPointerUp = [this](float dipX, float dipY) -> bool {
        (void)chrome_.onPointerUp({dipX, dipY});
        rebuildOverlay();
        return false;
    };
    cb.onPointerCancel = [this]() {
        (void)chrome_.onPointerUp({-1.0f, -1.0f});
        rebuildOverlay();
    };
    cb.onKeyDown = [this](uint32_t vkCode, bool ctrlDown, bool shiftDown) -> bool {
        const auto* n = services_.noteManager->findActive(noteId_);
        if (n == nullptr) return false;
        if (vkCode == kVkEscape) {
            if (auto* surface = window_.textSurface(); surface != nullptr && surface->isImeComposing()) {
                return false;
            }
            const auto ev = chrome_.handleEscapeKey(*n, services_.prefs->get());
            if (ev.kind != ui::note::NoteChromeEventKind::None) {
                applyChromeEvent(ev);
            } else {
                rebuildOverlay();
                ensureAnimationLoopIfNeeded();
                scheduleTimersIfNeeded();
            }
            return true;
        }
        if (ctrlDown && !shiftDown && vkCode == kVkKeyN) {
            if (services_.onCreateNewNoteRequested) services_.onCreateNewNoteRequested();
            return true;
        }
        if (ctrlDown && shiftDown && vkCode == kVkKeyL) {
            ui::note::NoteChromeEvent ev{};
            ev.kind = ui::note::NoteChromeEventKind::ToggleChecklist;
            applyChromeEvent(ev);
            return true;
        }
        return false;
    };
    cb.onAnimationTick = [this](float dtSec) -> bool {
        const bool chromeMoved = chrome_.advanceAnimations(dtSec);
        const bool dockMoved = dock_.advanceSpring(dtSec);
        if (chromeMoved) {
            window_.setOpacity(chrome_.currentSurfaceOpacity());
        }
        if (dockMoved) {
            applyCapsuleModeIfChanged(false);
            window_.setBoundsPhysical(dock_.currentPhysicalBounds());
        } else if (chromeMoved) {
            rebuildOverlay();
        }
        return chrome_.isAnimating() || dock_.isAnimating();
    };
    cb.onSystemPrefsChanged = [this]() {
        if (services_.sysPrefs->refresh()) {
            if (services_.onGlobalSettingsChanged) {
                services_.onGlobalSettingsChanged();
            } else {
                handleSystemPrefsChanged();
            }
        }
    };
    cb.onDisplayChanged = [this]() {
        const auto fresh = services_.screenBounds->queryDisplayLayout();
        handleDisplayChanged(fresh);
    };
    cb.onSessionEnding = [this]() {
        (void)services_.noteManager->flushNow();
    };
    cb.onCloseRequested = [this]() {
        window_.cancelOneShot();
        window_.stopAnimationLoop();
        (void)services_.noteManager->flushNow();
        if (services_.onCloseRequested) {
            services_.onCloseRequested(noteId_);
        }
    };
    cb.onFirstFramePresented = [this]() {
        if (services_.onFirstFramePresented) {
            services_.onFirstFramePresented(window_);
        }
    };

    const auto initialStyle = computeStyle();
    if (!window_.create(*services_.deviceHub, cfg, initialStyle, std::move(cb), error)) {
        return false;
    }
    if (window_.activeTier() != initialStyle.tier) {
        window_.setStyle(computeStyle(window_.activeTier()));
    }
    if (auto* surface = window_.textSurface(); surface != nullptr) {
        syncingFromCode_ = true;
        surface->setFont(domain::effectiveFont(*note, settings));
        surface->setTextUtf8(note->content);
        syncingFromCode_ = false;
    }

    applyCapsuleModeIfChanged(true);
    rebuildOverlay();
    if (showNow) {
        window_.show(activate && !dock_.isCapsuleVisualMode());
    }
    scheduleTimersIfNeeded();
    return true;
}

void NoteWindowHost::destroy() noexcept { window_.destroy(); }

void NoteWindowHost::refreshStyleAndOverlay() {
    if (!window_.isCreated()) return;
    const auto desired = computeStyle();
    window_.setStyle(desired);
    if (window_.activeTier() != desired.tier) {
        window_.setStyle(computeStyle(window_.activeTier()));
    }
    rebuildOverlay();
}

void NoteWindowHost::handleSystemPrefsChanged() {
    const auto& settings = services_.prefs->get();
    const bool reduceMotion = platform::resolveEffectiveReduceMotion(
        settings.reduceMotionOverride, services_.sysPrefs->current());
    chrome_.setReduceMotion(reduceMotion);
    dock_.setReduceMotion(reduceMotion);
    dock_.onSettingsChanged(settings);
    if (const auto* n = services_.noteManager->findActive(noteId_)) {
        chrome_.onSettingsChanged(*n, settings);
        window_.setOpacity(chrome_.currentSurfaceOpacity());
        if (!n->customFont.has_value()) {
            if (auto* surface = window_.textSurface(); surface != nullptr) {
                surface->setFont(domain::effectiveFont(*n, settings));
            }
        }
        if (!settings.dockEnabled && dock_.isDocked()) {
            const auto restored = dock_.expandedPhysicalBounds();
            dock_.undock();
            (void)services_.noteManager->updateDockState(noteId_, domain::DockEdge::None, false, 0);
            applyCapsuleModeIfChanged(true);
            window_.setBoundsPhysical(restored);
            scheduleTimersIfNeeded();
        }
    }
    refreshStyleAndOverlay();
    ensureAnimationLoopIfNeeded();
}

void NoteWindowHost::handleDisplayChanged(const domain::DisplayLayout& displays) {
    if (dock_.isDocked()) {
        if (dock_.reclampToDisplays(displays)) {
            (void)services_.noteManager->updateDockState(
                noteId_, dock_.edge(), true, dock_.offsetPx());
            applyCapsuleModeIfChanged(true);
            window_.setBoundsPhysical(dock_.currentPhysicalBounds());
            scheduleTimersIfNeeded();
        }
        return;
    }
    if (services_.noteManager->clampAllNotesToDisplay(displays) > 0) {
        if (const auto* note = services_.noteManager->findActive(noteId_)) {
            window_.setBoundsPhysical(
                platform::ScreenBounds::computeInitialPhysicalBounds(*note, displays));
        }
        scheduleTimersIfNeeded();
    }
}

void NoteWindowHost::showToast(std::string message) {
    chrome_.showToast(std::move(message), currentTokens().toastDurationMs);
    rebuildOverlay();
    scheduleTimersIfNeeded();
}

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
        case ui::note::NoteChromeEventKind::ToggleCodeBlock: {
            const std::string updated = (ev.kind == ui::note::NoteChromeEventKind::ToggleChecklist)
                ? ui::note::toggleChecklistLine(note->content)
                : ui::note::toggleMonospaceBlock(note->content);
            if (services_.noteManager->updateContent(noteId_, updated)) {
                if (auto* surface = window_.textSurface()) {
                    syncingFromCode_ = true;
                    surface->setTextUtf8(updated);
                    syncingFromCode_ = false;
                }
                rebuildOverlay();
                scheduleTimersIfNeeded();
            }
            break;
        }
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
    }
}

void NoteWindowHost::applyCapsuleModeIfChanged(bool force) {
    const bool capsule = dock_.isCapsuleVisualMode();
    const bool compactMin = dock_.needsCompactWindowMinSize();
    const bool capsuleChanged = force || (capsule != lastCapsuleMode_);
    const bool compactChanged = force || (compactMin != lastCompactMinSize_);
    if (!capsuleChanged && !compactChanged) return;
    lastCapsuleMode_ = capsule;
    lastCompactMinSize_ = compactMin;

    if (compactChanged) {
        const domain::SizeI minDip = compactMin
            ? domain::SizeI{domain::limits::kDockCapsuleMinWindowDip, domain::limits::kDockCapsuleMinWindowDip}
            : domain::SizeI{domain::limits::kMinNoteWidthDip, domain::limits::kMinNoteHeightDip};
        window_.setMinMaxSizeDip(minDip, {domain::limits::kMaxNoteWidthDip, domain::limits::kMaxNoteHeightDip});
        window_.setDragAndResizeEnabled(!capsule, !compactMin);
    }
    if (capsuleChanged) {
        window_.setEditorVisible(!capsule);
        window_.setDragAndResizeEnabled(!capsule, !compactMin);
        refreshStyleAndOverlay();
    }
}

void NoteWindowHost::rebuildOverlay(bool repaint) {
    if (!window_.isCreated()) return;
    const auto* note = services_.noteManager->findActive(noteId_);
    if (note == nullptr) return;
    const auto phys = window_.boundsPhysical();
    const float dpi = window_.dpiScale();
    const ui::kit::SizeF vp{platform::ScreenBounds::pxToDip(phys.width, dpi),
                            platform::ScreenBounds::pxToDip(phys.height, dpi)};
    ui::kit::UiDrawList uiList;
    if (dock_.isCapsuleVisualMode()) {
        dock_.buildCapsuleDrawList(vp, note->tint, currentTokens(), uiList);
        window_.setTopDragHintVisible(false);
    } else {
        chrome_.buildDrawList(vp, currentTokens(), *note, services_.prefs->get(), uiList);
        window_.setTopDragHintVisible(!chrome_.isToolbarVisible());
    }
    window_.setOverlayDrawList(toOverlayDrawList(uiList), repaint);
}

void NoteWindowHost::scheduleTimersIfNeeded() {
    if (!window_.isCreated()) return;
    const auto soonest = minDue(
        services_.noteManager->nextSaveDueInMs(),
        minDue(chrome_.nextDueInMs(), dock_.nextDueInMs()));
    if (!soonest.has_value()) { window_.cancelOneShot(); return; }
    const uint32_t delayMs = static_cast<uint32_t>(std::min<uint64_t>(*soonest + 16u, 60000u));
    window_.scheduleOneShot(delayMs, [this]() {
        (void)services_.noteManager->tick();
        if (const auto* n = services_.noteManager->findActive(noteId_)) {
            const bool chromeChanged = chrome_.tick(*n, services_.prefs->get());
            const bool dockChanged = dock_.tick();
            if (chromeChanged || dockChanged) {
                applyCapsuleModeIfChanged(false);
                if (dockChanged) window_.setBoundsPhysical(dock_.currentPhysicalBounds());
                window_.setOpacity(chrome_.currentSurfaceOpacity());
                rebuildOverlay();
                ensureAnimationLoopIfNeeded();
            }
        }
        scheduleTimersIfNeeded();
    });
}

void NoteWindowHost::ensureAnimationLoopIfNeeded() {
    if (chrome_.isAnimating() || dock_.isAnimating()) window_.startAnimationLoop();
    else window_.stopAnimationLoop();
}

} // namespace gn::shell
