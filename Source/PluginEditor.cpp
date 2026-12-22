#include "PluginEditor.h"
#include "BinaryData.h"

namespace
{
const char* sliderIds[] { "pitch", "rate", "depth", "drop", "time", "fb", "tone", "echo",
                          "cut", "res", "tail", "verb", "vol", "send" };
const char* comboIds[] { "wave", "lfo", "sync" };
const char* toggleIds[] { "trigger", "keyfollow" };

std::vector<std::byte> bytes (const char* data, int size)
{
    const auto* p = reinterpret_cast<const std::byte*> (data);
    return { p, p + size };
}
} // namespace

DubSirenEditor::DubSirenEditor (DubSirenProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    using namespace juce;
    auto options = WebBrowserComponent::Options {}
                       .withBackend (WebBrowserComponent::Options::Backend::webview2)
                       .withWinWebView2Options (WebBrowserComponent::Options::WinWebView2 {}
                                                    .withUserDataFolder (File::getSpecialLocation (File::tempDirectory).getChildFile ("DubSirenWebView"))
                                                    .withBackgroundColour (Colour (0xff5a0c2d)))
                       .withNativeIntegrationEnabled()
                       .withKeepPageLoadedWhenBrowserIsHidden()
                       .withResourceProvider ([this] (const auto& url) { return getResource (url); });

    for (auto* id : sliderIds)
        if (proc.state.getParameter (id) != nullptr)
            options = options.withOptionsFrom (*sliders.emplace_back (id, std::make_unique<WebSliderRelay> (id)).second);
    for (auto* id : comboIds)
        options = options.withOptionsFrom (*combos.emplace_back (id, std::make_unique<WebComboBoxRelay> (id)).second);
    for (auto* id : toggleIds)
        if (proc.state.getParameter (id) != nullptr)
            options = options.withOptionsFrom (*toggles.emplace_back (id, std::make_unique<WebToggleButtonRelay> (id)).second);

    options = options
        .withNativeFunction ("kill", [this] (const Array<var>&, auto complete) { proc.killEcho(); complete ({}); })
        .withNativeFunction ("getUi", [this] (const Array<var>&, auto complete)
        {
            DynamicObject::Ptr o (new DynamicObject());
            o->setProperty ("fx", DubSirenProcessor::isFx);
            o->setProperty ("preset", proc.uiPreset);
            o->setProperty ("mine", proc.uiMine);
            complete (var (o.get()));
        })
        .withNativeFunction ("setUi", [this] (const Array<var>& args, auto complete)
        {
            if (args.size() >= 2)
            {
                proc.uiPreset = args[0].toString();
                proc.uiMine = args[1].toString();
            }
            complete ({});
        });

    web = std::make_unique<WebBrowserComponent> (options);

    auto param = [this] (const String& id) { return proc.state.getParameter (id); };
    for (auto& [id, r] : sliders)
        sliderAttachments.push_back (std::make_unique<WebSliderParameterAttachment> (*param (id), *r, nullptr));
    for (auto& [id, r] : combos)
        comboAttachments.push_back (std::make_unique<WebComboBoxParameterAttachment> (*param (id), *r, nullptr));
    for (auto& [id, r] : toggles)
        toggleAttachments.push_back (std::make_unique<WebToggleButtonParameterAttachment> (*param (id), *r, nullptr));

    addAndMakeVisible (*web);
    web->goToURL (WebBrowserComponent::getResourceProviderRoot());

    setResizable (true, true);
    setResizeLimits (640, 520, 1600, 1200);
    setSize (960, 680);
    startTimerHz (30);
}

DubSirenEditor::~DubSirenEditor() { stopTimer(); }

void DubSirenEditor::resized() { web->setBounds (getLocalBounds()); }

void DubSirenEditor::timerCallback()
{
    // Waveform for the ring around the mandala, plus whether the siren is held.
    float s[768];
    proc.readScope (s, 768);
    juce::Array<juce::var> pts;
    pts.ensureStorageAllocated (256);
    for (int i = 0; i < 256; ++i)
        pts.add (std::round (s[i * 3] * 1000.0f) / 1000.0f);

    juce::DynamicObject::Ptr o (new juce::DynamicObject());
    o->setProperty ("s", pts);
    o->setProperty ("on", proc.isSounding());
    web->emitEventIfBrowserIsVisible ("scope", juce::var (o.get()));
}

std::optional<juce::WebBrowserComponent::Resource> DubSirenEditor::getResource (const juce::String& url)
{
    const auto path = url == "/" ? juce::String ("index.html") : url.fromFirstOccurrenceOf ("/", false, false);

    struct Entry { const char* path; const char* data; int size; const char* mime; };
    const Entry entries[] {
        { "index.html", BinaryData::index_html, BinaryData::index_htmlSize, "text/html" },
        { "juce/index.js", BinaryData::index_js, BinaryData::index_jsSize, "text/javascript" },
        { "juce/check_native_interop.js", BinaryData::check_native_interop_js, BinaryData::check_native_interop_jsSize, "text/javascript" },
        { "mandala.webp", BinaryData::mandala_webp, BinaryData::mandala_webpSize, "image/webp" },
        { "octo.webp", BinaryData::octo_webp, BinaryData::octo_webpSize, "image/webp" },
        { "fonts/barlow-500.woff2", BinaryData::barlow500_woff2, BinaryData::barlow500_woff2Size, "font/woff2" },
        { "fonts/barlow-700.woff2", BinaryData::barlow700_woff2, BinaryData::barlow700_woff2Size, "font/woff2" },
        { "fonts/berkshire-swash.woff2", BinaryData::berkshireswash_woff2, BinaryData::berkshireswash_woff2Size, "font/woff2" },
    };

    for (const auto& e : entries)
        if (path == e.path)
            return juce::WebBrowserComponent::Resource { bytes (e.data, e.size), e.mime };

    return std::nullopt;
}
