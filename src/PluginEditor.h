/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "PluginProcessor.h"
#include "suite/AnalogUnisonStrip.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/PatchBrowserComponent.h"
#include "ui/BenderPaddle.h"
#include "ui/JX8PControl.h"
#include "ui/JX8PLook.h"
#include "ui/KeyboardView.h"
#include "ui/Pg800Panel.h"
#include "ui/TelemetryPanel.h"
#include "ui/VfdDisplay.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <vector>

struct DroppedFilePlan {
    std::vector<juce::File> romFiles;
    std::vector<juce::File> patchFiles;
    int ignoredCount = 0;
};

// Pure file-drop classifier: prioritizes ROMs ahead of SysEx/patch files and ignores junk.
DroppedFilePlan classifyDroppedFiles(const juce::StringArray& paths);

class OpenJX8PEditor : public juce::AudioProcessorEditor,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer {
public:
    static constexpr int kLogicalW    = 1440;
    static constexpr int kTopBarH     = 34;
    static constexpr int kFooterH     = 20;
    static constexpr int kProgrammerY = 446;
    static constexpr int kKeybedY     = kProgrammerY + jx8p_ui::Pg800Panel::kDeckHeight;
    static constexpr int kCollapsedH  = kKeybedY + 240;
    static constexpr int kExpandedH   = kCollapsedH + jx8p_ui::TelemetryPanel::kDeckHeight;
    static constexpr int kCollapsedTotalH = kCollapsedH + kFooterH;
    static constexpr int kExpandedTotalH  = kExpandedH + kFooterH;

    explicit OpenJX8PEditor(OpenJX8PProcessor& processor);
    ~OpenJX8PEditor() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void focusLost(FocusChangeType cause) override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // Public control & test inspection surface
    void setPg800Expanded(bool expanded);
    bool isPg800Expanded() const noexcept { return pg800Expanded_; }
    void setClassicBenderMode(bool classic);
    void toggleSettingsOverlay(bool show);
    void toggleBrowserOverlay(bool show);
    void refreshFromProcessorNow();
    void releaseAllPerformanceInputs();

    // Pure QWERTY test seam: evaluates key states with modifier-safe note release.
    void syncQwertyKeys(const std::function<bool(int)>& isKeyDownFn,
                        juce::ModifierKeys mods,
                        bool forceEnable = false);

    // Geometry & UI widget accessors for automated verification
    juce::Rectangle<int> logicalToScreenRect(juce::Component& target) const;
    jx8p_ui::VfdDisplay& vfdDisplay() noexcept { return vfd_; }
    jx8p_ui::PerformanceWheelBay& wheelBay() noexcept { return wheelBay_; }
    jx8p_ui::KeyboardView& keyboardView() noexcept { return keyboard_; }
    jx8p_ui::Pg800Panel& pg800Panel() noexcept { return pg800_; }
    jx8p_ui::TelemetryPanel& telemetryPanel() noexcept { return telemetry_; }
    suite::AnalogUnisonStrip& unisonStrip() noexcept { return unisonStrip_; }
    const std::vector<jx8p_ui::JX8PControl*>& leftCheekControls() const noexcept { return cheekControls_; }
    juce::Component& stageComponent() noexcept { return stage_; }
    juce::Component& pg800ToggleButton() noexcept { return pg800ToggleBtn_; }
    int openMenuCount() const noexcept { return openMenuCount_; }
    int hoverRepaintCount() const noexcept { return hoverRepaints_; }
    bool isSettingsOverlayOpen() const noexcept { return settingsDialog_ != nullptr && settingsDialog_->isVisible(); }
    bool isBrowserOverlayOpen() const noexcept { return patchBrowser_ != nullptr && patchBrowser_->isVisible(); }

    struct MembranePadDef {
        jx8p::JX8PBoard::Button button;
        juce::Rectangle<float> rect;
        juce::Colour fill;
        juce::Colour ink;
        const char* line1;
        const char* line2;
        const char* cornerGlyph;
        bool hasRedSlitLed = false;
        int ledIndex = -1; // 0..5 -> Poly, Unison, Solo, AtVib, AtBrill, AtVol
        const char* presetNameAbove = nullptr;
    };

    struct EditMapCell {
        uint8_t editCode;
        uint8_t paramIndex; // 0..47, or 255 for MIDI-only display cell
        const char* label;
        juce::Rectangle<float> rect;
    };

    const std::vector<MembranePadDef>& membranePads() const noexcept { return pads_; }
    const std::vector<EditMapCell>& editMapCells() const noexcept { return editCells_; }

private:
    class SafeTopButton final : public juce::TextButton {
    public:
        enum class Chevron : uint8_t { None = 0, Down, Up, Left, Right };
        explicit SafeTopButton(const juce::String& text) : juce::TextButton(text) {}
        std::function<void(const juce::MouseWheelDetails&)> onWheel;
        Chevron chevron = Chevron::None;

        void mouseDown(const juce::MouseEvent& e) override {
            menuGesture_ = jx8p_ui::isMenuTrigger(e);
            if (menuGesture_) return;
            juce::TextButton::mouseDown(e);
        }
        void mouseDrag(const juce::MouseEvent& e) override {
            if (menuGesture_ || jx8p_ui::isMenuTrigger(e)) return;
            juce::TextButton::mouseDrag(e);
        }
        void mouseUp(const juce::MouseEvent& e) override {
            if (menuGesture_ || jx8p_ui::isMenuTrigger(e)) {
                menuGesture_ = false;
                setState(juce::Button::buttonNormal);
                return;
            }
            juce::TextButton::mouseUp(e);
        }
        bool menuGesture_ = false;
        void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
            if (onWheel && w.deltaY != 0.0f) {
                onWheel(w);
                return;
            }
            juce::TextButton::mouseWheelMove(e, w);
        }
        void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
            if (chevron == Chevron::Left || chevron == Chevron::Right) {
                getLookAndFeel().drawButtonBackground(g, *this, findColour(buttonColourId), highlighted, down);
                const auto c = getLocalBounds().toFloat().getCentre();
                const float dir = (chevron == Chevron::Right) ? 1.0f : -1.0f;
                juce::Path tri;
                tri.addTriangle(c.x - dir * 3.0f, c.y - 4.0f, c.x - dir * 3.0f, c.y + 4.0f, c.x + dir * 3.5f, c.y);
                g.setColour(findColour(textColourOffId));
                g.fillPath(tri);
                return;
            }
            juce::TextButton::paintButton(g, highlighted, down);
            if (chevron == Chevron::Down || chevron == Chevron::Up) {
                const float ax = float(getWidth()) - 11.0f;
                const float ay = float(getHeight()) * 0.5f;
                juce::Path tri;
                if (chevron == Chevron::Down)
                    tri.addTriangle(ax - 3.2f, ay - 2.0f, ax + 3.2f, ay - 2.0f, ax, ay + 2.6f);
                if (chevron == Chevron::Up)
                    tri.addTriangle(ax - 3.2f, ay + 2.2f, ax + 3.2f, ay + 2.2f, ax, ay - 2.4f);
                g.setColour(findColour(textColourOffId));
                g.fillPath(tri);
            }
        }
    };

    // Scaled 1440 x (700|1240) hardware stage component holding all faceplate and PG-800 children.
    class Stage final : public juce::Component,
                        public juce::SettableTooltipClient {
    public:
        explicit Stage(OpenJX8PEditor& owner) : owner_(owner) { setOpaque(true); }
        void paint(juce::Graphics& g) override { owner_.paintStage(g); }
        void mouseDown(const juce::MouseEvent& e) override { owner_.stageMouseDown(e); }
        void mouseUp(const juce::MouseEvent& e) override { owner_.stageMouseUp(e); }
        void mouseMove(const juce::MouseEvent& e) override { owner_.stageMouseMove(e); }
        void mouseExit(const juce::MouseEvent& e) override { owner_.stageMouseExit(e); }
    private:
        OpenJX8PEditor& owner_;
    };

    void timerCallback() override;
    void buildMembraneGeometry();
    void buildEditMapGeometry();
    void rebuildStaticBgIfNeeded(double scaleFactor);
    void paintStage(juce::Graphics& g);
    void paintFaceplateSilkscreen(juce::Graphics& g) const;
    void paintTopBar(juce::Graphics& g) const;
    void paintDynamicMembrane(juce::Graphics& g) const;
    void stageMouseDown(const juce::MouseEvent& e);
    void stageMouseUp(const juce::MouseEvent& e);
    void stageMouseMove(const juce::MouseEvent& e);
    void stageMouseExit(const juce::MouseEvent& e);
    void layoutStageChildren();
    void syncUiFromSnapshot(const JX8PUiSnapshot& snap);
    void showParamMenu(std::vector<juce::String> paramIds, juce::Component& anchor);
    void populateBankSelector();
    int computeFittedWidth(int targetLogicalH) const;
    void openRomChooser();
    void openSysexImportChooser();
    void openSysexExportChooser();
    void openNvramBackupChooser();
    void openNvramRestoreChooser();
    void openPatchZipExportChooser();

    OpenJX8PProcessor& proc_;
    jx8p_ui::JX8PLook look_;
    Stage stage_{ *this };
    std::unique_ptr<juce::TooltipWindow> tooltipWindow_;

    // Unified 34 px top studio utility bar controls
    juce::ComboBox bankBox_;
    SafeTopButton prevPatchBtn_{ "<" };
    SafeTopButton patchBannerBtn_{ "[C01] BA JP08 02" };
    SafeTopButton nextPatchBtn_{ ">" };
    SafeTopButton loadRomBtn_{ "LOAD ROM" };
    SafeTopButton importSyxBtn_{ "IMPORT .SYX" };
    SafeTopButton saveSyxBtn_{ "SAVE .SYX" };
    SafeTopButton abABtn_{ "A" };
    SafeTopButton abBBtn_{ "B" };
    SafeTopButton abCopyBtn_{ "A>B" };
    SafeTopButton undoBtn_{ "UNDO" };
    SafeTopButton redoBtn_{ "REDO" };
    SafeTopButton pg800ToggleBtn_{ "TELEMETRY v" };
    SafeTopButton settingsBtn_{ "SETTINGS" };
    SafeTopButton panicBtn_{ "PANIC" };
    juce::Rectangle<int> topMeterRect_;
    juce::Rectangle<int> statusPillRect_;

    // 1985 JX-8P faceplate widgets
    jx8p_ui::VfdDisplay vfd_;
    jx8p_ui::PerformanceWheelBay wheelBay_{ look_ };
    jx8p_ui::KeyboardView keyboard_{ look_ };
    jx8p_ui::Pg800Panel pg800_{ proc_, look_ };
    jx8p_ui::TelemetryPanel telemetry_{ proc_, look_ };
    suite::AnalogUnisonStrip unisonStrip_;

    juce::OwnedArray<jx8p_ui::JX8PControl> ownedCheekControls_;
    jx8p_ui::JX8PControl* volSlider_ = nullptr;
    jx8p_ui::JX8PControl* atSlider_ = nullptr;
    jx8p_ui::JX8PControl* editSlider_ = nullptr;
    jx8p_ui::JX8PControl* bendRangeSw_ = nullptr;
    jx8p_ui::JX8PControl* portaSlider_ = nullptr;
    jx8p_ui::JX8PControl* portaOnSw_ = nullptr;
    std::vector<jx8p_ui::JX8PControl*> cheekControls_;

    juce::Rectangle<float> cartSlotRect_{ 24.0f, 76.0f, 128.0f, 36.0f };
    std::vector<MembranePadDef> pads_;
    std::vector<EditMapCell> editCells_;

    // Overlays (created lazily and cleanly destroyed)
    std::unique_ptr<suite::PatchBrowserComponent> patchBrowser_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settingsDialog_;
    std::unique_ptr<juce::FileChooser> fileChooser_;

    // Cached static faceplate background keyed strictly by physical pixel scale factor
    juce::Image staticBg_;
    double staticBgScale_ = 0.0;

    // Live UI & interaction state
    JX8PUiSnapshot lastSnap_{};
    bool pg800Expanded_ = false;
    bool dragHover_ = false;
    int pressedPadIdx_ = -1;
    int hoveredPadIdx_ = -1;
    int hoveredEditCellIdx_ = -1;
    bool cartSlotHovered_ = false;
    int openMenuCount_ = 0;
    int hoverRepaints_ = 0;
    uint32_t blinkTick_ = 0;
    uint64_t auditionGen_ = 0;
    bool auditionActive_ = false;
    float lastPaintedPeakL_ = -1.0f;
    float lastPaintedPeakR_ = -1.0f;
    std::array<bool, 128> qwertyHeldNotes_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenJX8PEditor)
};
