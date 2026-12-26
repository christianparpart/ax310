// SPDX-License-Identifier: Apache-2.0
#include "DeviceBridge.hpp"

#include "DesktopApplications.hpp"

#include <QColor>
#include <QFile>
#include <QMetaType>
#include <QString>
#include <QVariantMap>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <span>
#include <utility>
#include <variant>

namespace ax310::app
{

namespace
{
    /// How long one poll waits for a report before the loop gets a chance to
    /// notice a stop request.
    constexpr std::chrono::milliseconds PollTimeout { 100 };

    /// The deck's screen, in pixels. A frame of any other size is ignored by the
    /// hardware without complaint.
    constexpr int ScreenWidth = 800;
    constexpr int ScreenHeight = 480;

    /// How long to wait before trying to connect again.
    constexpr std::chrono::milliseconds ReconnectInterval { 2000 };

    /// How often the worker says it is still going round.
    constexpr std::chrono::milliseconds HeartbeatInterval { 5000 };

    /// A visitor made from a set of lambdas -- the standard std::visit idiom.
    template <typename... Ts>
    struct Overloaded: Ts...
    {
        using Ts::operator()...;
    };
} // namespace

void registerDeviceMetaTypes()
{
    qRegisterMetaType<Button>();
    qRegisterMetaType<KnobId>();
    qRegisterMetaType<Touch>();
    qRegisterMetaType<TouchPhase>();
    qRegisterMetaType<ConnectionState>();
}

DeviceBridge::DeviceBridge(LogLevel logLevel, QObject* parent):
    QObject(parent),
    _ownedTransport { std::make_unique<HidApiTransport>() },
    _ownedClock { std::make_unique<SystemClock>() },
    _ownedConsole { std::make_unique<SystemConsole>() },
    _ownedLogger { std::make_unique<ConsoleLogger>(*_ownedConsole, logLevel) },
    _transport { *_ownedTransport },
    _clock { *_ownedClock },
    _logger { *_ownedLogger },
    _device { _transport, _clock, _logger, *this }
{
    _shortcutsEnabled = true;
    _shortcuts = loadButtonShortcuts();
    QObject::connect(this, &DeviceBridge::buttonPressed, this, [this](Button button) {
        if (_device.isConnected())
            triggerButtonShortcut(static_cast<int>(indexOf(button)));
    }, Qt::QueuedConnection);
}

DeviceBridge::DeviceBridge(IHidTransport& transport, IClock& clock, ILogger& logger, QObject* parent):
    QObject(parent),
    _transport { transport },
    _clock { clock },
    _logger { logger },
    _device { _transport, _clock, _logger, *this }
{
}

DeviceBridge::~DeviceBridge()
{
    stop();
}

void DeviceBridge::setEffectState(EffectState const& state)
{
    _device.setEffectState(state);
}

EffectState DeviceBridge::effectState() const
{
    return _device.effectState();
}

void DeviceBridge::start()
{
    if (_isRunning.exchange(true))
        return;

    _worker = std::thread(&DeviceBridge::run, this);
}

void DeviceBridge::stop()
{
    if (!_isRunning.exchange(false))
        return;

    if (_worker.joinable())
        _worker.join();

    _device.disconnect();
}

bool DeviceBridge::isConnected() const
{
    return _device.isConnected();
}

void DeviceBridge::run()
{
    // A poll that times out logs nothing, so an idle deck and a wedged worker
    // look identical in the trace. The heartbeat tells them apart.
    auto lastBeat = _clock.now();
    std::size_t polls = 0;

    while (_isRunning.load())
    {
        if (_clock.now() - lastBeat >= HeartbeatInterval)
        {
            logTo(_logger, LogLevel::Debug, "worker alive: {} polls since the last beat", polls);
            polls = 0;
            lastBeat = _clock.now();
        }

        if (!_device.isConnected())
        {
            // A base-mode deck answers Connecting and has to re-enumerate, so
            // that outcome waits exactly like a failure does.
            auto const state = _device.connect();
            if (!state || *state != ConnectionState::Connected)
            {
                _clock.sleepFor(ReconnectInterval);
                continue;
            }

            // Published on this thread, not the GUI's: connect() has just spent
            // twelve USB round trips reading these, and they belong to the
            // connect rather than to whoever asks first.
            _levelsWantReading.store(false);
            publishDeviceState();
            if (_shortcutsEnabled)
                _buttonColoursWantWriting.store(true);
            continue;
        }

        if (_buttonColoursWantWriting.exchange(false))
            applyButtonColours();

        if (_levelsWantReading.exchange(false))
        {
            if (auto const read = _device.readLevels(); !read)
                logTo(_logger,
                      LogLevel::Warning,
                      "could not re-read the levels: {}",
                      describe(read.error()));

            publishDeviceState();
        }

        ++polls;
        if (auto const polled = _device.poll(PollTimeout); !polled)
        {
            logTo(_logger, LogLevel::Warning, "Read failed: {}", describe(polled.error()));
            _device.disconnect();
        }
    }
}

QVariantList DeviceBridge::buttonShortcuts() const
{
    std::lock_guard<std::mutex> const lock { _shortcutsMutex };
    QVariantList list;
    for (auto const& shortcut: _shortcuts)
    {
        list.append(QVariantMap {
            { QStringLiteral("name"), shortcut.name },
            { QStringLiteral("action"), shortcut.action },
            { QStringLiteral("target"), shortcut.target },
            { QStringLiteral("colour"), shortcut.colour },
        });
    }
    return list;
}

QString DeviceBridge::buttonStatus() const
{
    return _buttonStatus;
}

QVariantList DeviceBridge::installedApplications() const
{
    return _installedApplications;
}

void DeviceBridge::refreshInstalledApplications()
{
    QVariantList apps;
    for (auto const& app: desktopApplications())
        apps.append(QVariantMap {
            { QStringLiteral("id"), app.id },
            { QStringLiteral("name"), app.name },
        });
    _installedApplications = apps;
    emit installedApplicationsChanged();
}

QString DeviceBridge::saveButtonShortcut(int index, QString const& name, QString const& action,
                                         QString const& target, QString const& colour)
{
    if (index < 0 || index >= static_cast<int>(ButtonCount))
        return QStringLiteral("Botón no válido.");

    ButtonShortcut const shortcut { name.trimmed(), action, target.trimmed(), colour.trimmed().toUpper() };
    if (auto const error = validateButtonShortcut(shortcut); !error.isEmpty())
        return error;

    if (shortcut.action == QStringLiteral("desktop"))
    {
        auto const apps = desktopApplications();
        if (std::none_of(apps.cbegin(), apps.cend(), [&](DesktopApplication const& app) { return app.id == shortcut.target; }))
            return QStringLiteral("Selecciona una aplicación disponible.");
    }

    auto const button = static_cast<Button>(index);
    if (_shortcutsEnabled && !storeButtonShortcut(button, shortcut))
        return QStringLiteral("No se pudo guardar la configuración.");

    {
        std::lock_guard<std::mutex> const lock { _shortcutsMutex };
        _shortcuts[indexOf(button)] = shortcut;
    }

    if (_shortcutsEnabled)
        _buttonColoursWantWriting.store(true);

    emit buttonShortcutsChanged();
    return {};
}

void DeviceBridge::triggerButtonShortcut(int index)
{
    if (index < 0 || index >= static_cast<int>(ButtonCount) || !_shortcutsEnabled)
        return;

    ButtonShortcut shortcut;
    {
        std::lock_guard<std::mutex> const lock { _shortcutsMutex };
        shortcut = _shortcuts[static_cast<std::size_t>(index)];
    }
    _buttonStatus = QStringLiteral("%1 · %2").arg(shortcut.name, launchButtonShortcut(shortcut));
    emit buttonStatusChanged();
}

void DeviceBridge::applyButtonColours()
{
    ButtonShortcuts shortcuts;
    {
        std::lock_guard<std::mutex> const lock { _shortcutsMutex };
        shortcuts = _shortcuts;
    }

    // The driver uses a ten-millisecond gap for writes to the shared LED address.
    // Keep the same pacing and use only its hardware-confirmed colour API.
    constexpr std::chrono::milliseconds ColourGap { 10 };
    for (auto const button: AllButtons)
    {
        _clock.sleepFor(ColourGap);
        QColor const colour(shortcuts[indexOf(button)].colour);
        auto const level = protocol::DefaultButtonBrightnessPercent;
        auto const red = protocol::scaledChannel(static_cast<std::uint8_t>(colour.red()), level);
        auto const green = protocol::scaledChannel(static_cast<std::uint8_t>(colour.green()), level);
        auto const blue = protocol::scaledChannel(static_cast<std::uint8_t>(colour.blue()), level);
        if (auto const result = _device.setButtonColour(button, red, green, blue); !result)
            logTo(_logger, LogLevel::Warning, "setButtonColour failed: {}", describe(result.error()));
    }
}

void DeviceBridge::setKnobLedBrightness(int percent)
{
    if (auto const result = _device.setKnobLedBrightness(percent); !result)
        logTo(_logger, LogLevel::Warning, "setKnobLedBrightness failed: {}", describe(result.error()));
}

void DeviceBridge::publishDeviceState()
{
    // Read from the driver rather than from the wire: it went to the deck for
    // these when it connected, and asking twice would only invite the two
    // answers to differ.
    emit mixChanged(selectedMix());

    for (auto const mix: AllMixes)
    {
        for (auto const knob: AllKnobs)
        {
            // A level the deck never answered for is left where it was. Drawing
            // a track at silence because a read failed says something false
            // about the hardware, and says it as confidently as a real reading.
            auto const level = _device.level(mix, knob);
            if (!level)
            {
                logTo(_logger,
                      LogLevel::Debug,
                      "the deck has not said what the {} mix's {} level is",
                      nameOf(mix),
                      nameOf(knob));
                continue;
            }

            // Through rememberLevel like every other route, so what the deck
            // says the microphone is at counts as a level it has been seen at.
            rememberLevel(static_cast<int>(indexOf(mix)),
                          static_cast<int>(indexOf(knob)),
                          level->asPercent());

            emit levelChanged(static_cast<int>(indexOf(mix)),
                              static_cast<int>(indexOf(knob)),
                              level->asPercent());
        }
    }
}

QStringList DeviceBridge::trackNames() const
{
    QStringList names;
    names.reserve(static_cast<qsizetype>(KnobCount));
    for (auto const knob: AllKnobs)
    {
        auto const label = nameOf(knob);
        names.append(QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size())));
    }

    return names;
}

QVariantList DeviceBridge::parameters() const
{
    QVariantList rows;
    rows.reserve(static_cast<qsizetype>(protocol::Parameters.size()));

    for (auto const& info: protocol::Parameters)
    {
        QVariantMap row;
        row["id"] = static_cast<int>(indexOf(info.id));
        row["name"] = QString::fromUtf8(info.name.data(), static_cast<qsizetype>(info.name.size()));
        row["unit"] = QString::fromUtf8(info.unit.data(), static_cast<qsizetype>(info.unit.size()));
        row["effect"] = static_cast<int>(info.effect);
        auto const effectName = nameOf(info.effect);
        row["effectName"] =
            QString::fromUtf8(effectName.data(), static_cast<qsizetype>(effectName.size()));
        row["minimum"] = info.minimum;
        row["maximum"] = info.maximum;
        rows.append(row);
    }

    return rows;
}

int DeviceBridge::parameterValue(int parameter) const
{
    if (parameter < 0 || std::cmp_greater_equal(parameter, protocol::Parameters.size()))
        return 0;

    return _device.parameter(static_cast<protocol::Parameter>(parameter));
}

void DeviceBridge::setParameter(int parameter, int value)
{
    if (parameter < 0 || std::cmp_greater_equal(parameter, protocol::Parameters.size()))
    {
        logTo(_logger, LogLevel::Warning, "qml asked for unknown parameter {}", parameter);
        return;
    }

    auto const id = static_cast<protocol::Parameter>(parameter);
    if (auto const result = _device.setParameter(id, value); !result)
    {
        logTo(_logger, LogLevel::Warning, "setParameter failed: {}", describe(result.error()));
        return;
    }

    // Echoed from what the driver actually holds, not from what was asked for,
    // so a clamped value corrects the control rather than leaving it lying.
    emit parameterChanged(parameter, _device.parameter(id));
}

void DeviceBridge::setLevel(int mix, int knob, int percent)
{
    if (mix < 0 || std::cmp_greater_equal(mix, MixCount) || knob < 0
        || std::cmp_greater_equal(knob, KnobCount))
    {
        logTo(_logger, LogLevel::Warning, "qml asked for mix {} knob {}", mix, knob);
        return;
    }

    auto const level = Level::fromPercent(percent);
    auto const result =
        _device.setLevel(static_cast<MixId>(mix), static_cast<KnobId>(knob), level);
    if (!result)
    {
        logTo(_logger, LogLevel::Warning, "setLevel failed: {}", describe(result.error()));
        return;
    }

    rememberLevel(mix, knob, level.asPercent());
    emit levelChanged(mix, knob, level.asPercent());
}

void DeviceBridge::selectMix(int mix)
{
    if (mix < 0 || std::cmp_greater_equal(mix, MixCount))
    {
        logTo(_logger, LogLevel::Warning, "qml asked for unknown mix {}", mix);
        return;
    }

    auto const chosen = static_cast<MixId>(mix);
    if (auto const result = _device.selectMix(chosen); !result)
    {
        logTo(_logger, LogLevel::Warning, "selectMix failed: {}", describe(result.error()));
        return;
    }

    // The levels want reading back rather than assuming: the rings now display
    // the other mix's row, and what that row holds is the deck's to say. Asked
    // for here and done by the worker, because it is a dozen USB round trips and
    // this is the thread that has to draw the next frame.
    _levelsWantReading.store(true);

    // The mix itself is published now. The five writes it took have already been
    // made, so the panel is repainting to something the deck has been told.
    publishDeviceState();
}

void DeviceBridge::rememberLevel(int mix, int knob, int percent)
{
    std::lock_guard<std::mutex> const lock { _levelsMutex };
    _levels[static_cast<std::size_t>(mix)][static_cast<std::size_t>(knob)] = percent;

    // What monitoring is restored to is any level this track has been seen at,
    // not only one that setMicMonitor itself silenced. The Mute mic tile, a knob
    // turned down to nothing and a push of that knob all reach zero by their own
    // route, and after any of them a restore had nothing recorded and went to
    // full scale -- louder than the person had it, which is the wrong way to be
    // wrong, and a push of a physical knob is an easy accident.
    if (percent > 0 && std::cmp_equal(mix, indexOf(MixId::Creator))
        && std::cmp_equal(knob, indexOf(KnobId::Mic)))
        _monitorRestoreLevel = percent;
}

int DeviceBridge::levelPercent(int mix, int knob) const
{
    if (mix < 0 || std::cmp_greater_equal(mix, MixCount) || knob < 0
        || std::cmp_greater_equal(knob, KnobCount))
        return 0;

    std::lock_guard<std::mutex> const lock { _levelsMutex };
    return _levels[static_cast<std::size_t>(mix)][static_cast<std::size_t>(knob)];
}

int DeviceBridge::selectedMix() const noexcept
{
    return static_cast<int>(indexOf(_device.selectedMix()));
}

bool DeviceBridge::micMonitor() const
{
    return levelPercent(static_cast<int>(indexOf(MixId::Creator)),
                        static_cast<int>(indexOf(KnobId::Mic)))
           > 0;
}

void DeviceBridge::setMicMonitor(bool enabled)
{
    auto const creatorMix = static_cast<int>(indexOf(MixId::Creator));
    auto const micTrack = static_cast<int>(indexOf(KnobId::Mic));
    if (!enabled)
    {
        setLevel(creatorMix, micTrack, 0);
        return;
    }

    // rememberLevel keeps the last level this track was actually seen at, so
    // there is nothing to record here -- only something to put back.
    //
    // Read and the lock let go before the write, which takes it again on the way
    // through rememberLevel.
    int restore = 0;
    {
        std::lock_guard<std::mutex> const lock { _levelsMutex };
        restore = _monitorRestoreLevel;
    }

    setLevel(creatorMix, micTrack, restore);
}

bool DeviceBridge::panelShowsEffects() const noexcept
{
    return _panelShowsEffects;
}

void DeviceBridge::setPanelShowsEffects(bool showing)
{
    if (_panelShowsEffects == showing)
        return;

    _panelShowsEffects = showing;
    emit panelShowsEffectsChanged(showing);
}

void DeviceBridge::sendScreen(QByteArray const& jpeg)
{
    auto const frame = std::span { reinterpret_cast<std::uint8_t const*>(jpeg.constData()),
                                   static_cast<std::size_t>(jpeg.size()) };

    if (auto const result = _device.sendScreen(frame); !result)
        logTo(_logger, LogLevel::Warning, "sendScreen failed: {}", describe(result.error()));
}

void DeviceBridge::sendFrame(int width, int height, QByteArray const& jpeg)
{
    if (width != ScreenWidth || height != ScreenHeight)
    {
        // Worth an error rather than a note: the deck accepts the transfer and
        // then shows nothing, so a wrong size looks exactly like a dead screen.
        // Said once per size, though -- at thirty frames a second the repeat
        // buried everything else in the log, which is its own kind of unhelpful.
        if (width != _reportedBadWidth || height != _reportedBadHeight)
        {
            _reportedBadWidth = width;
            _reportedBadHeight = height;
            logTo(_logger,
                  LogLevel::Error,
                  "frame is {}x{}, the deck needs {}x{} -- it will be ignored",
                  width,
                  height,
                  ScreenWidth,
                  ScreenHeight);
        }
        return;
    }

    _reportedBadWidth = 0;
    _reportedBadHeight = 0;

    logTo(_logger, LogLevel::Debug, "frame: {}x{}, {} bytes", width, height, jpeg.size());

    // Writes the next frame to a file and stops. The panel is the one surface
    // whose contents cannot be inspected any other way -- it lives on the device,
    // and asking somebody to read numbers off a 5" screen across a desk is not a
    // diagnosis.
    // Overwrites, so the file always holds what the deck is showing now. Dumping
    // only the first frame caught the panel mid-connect, before the levels had
    // been read back, and made a half-drawn moment look like a bug.
    if (auto const path = qEnvironmentVariable("AX310_DUMP_FRAME"); !path.isEmpty())
    {
        QFile file { path };
        if (file.open(QIODevice::WriteOnly))
            file.write(jpeg);
    }

    sendScreen(jpeg);
}

void DeviceBridge::noteGrabResized(int width, int height)
{
    if (width == _reportedGrabWidth && height == _reportedGrabHeight)
        return;

    _reportedGrabWidth = width;
    _reportedGrabHeight = height;

    // Not a fault: a desktop at 125% scaling grabs 1000x600 for an 800x480 item,
    // and the frame is resized before it goes out. Logged because a silent
    // resize is a silent quality loss, and because it names the cause if the
    // panel ever looks soft.
    logTo(_logger,
          LogLevel::Info,
          "window grab is {}x{}, resizing to {}x{} for the deck",
          width,
          height,
          ScreenWidth,
          ScreenHeight);
}

void DeviceBridge::log(QString const& level, QString const& message)
{
    auto const named = levelFromName(level.toStdString());
    if (!named)
    {
        logTo(_logger,
              LogLevel::Warning,
              "qml asked for unknown log level '{}': {}",
              level.toStdString(),
              message.toStdString());
        return;
    }

    logTo(_logger, *named, "[qml] {}", message.toStdString());
}

void DeviceBridge::onDeviceEvent(DeviceEvent const& event)
{
    // Traced before the fan-out, so a missing signal can be told apart from an
    // event that was never decoded in the first place.
    std::visit(Overloaded {
                   [this](ButtonPressed const& e) {
                       logTo(_logger, LogLevel::Debug, "event: button {}", nameOf(e.button));
                   },
                   [this](KnobPushed const& e) {
                       logTo(_logger, LogLevel::Debug, "event: knob {} pushed", indexOf(e.knob));
                   },
                   [this](KnobTouched const& e) {
                       logTo(_logger,
                             LogLevel::Debug,
                             "event: knob {} touch={}",
                             indexOf(e.knob),
                             e.touch == Touch::Touched);
                   },
                   [this](KnobVolumeChanged const& e) {
                       logTo(_logger,
                             LogLevel::Debug,
                             "event: knob {} volume={} in the {} mix",
                             indexOf(e.knob),
                             e.volume,
                             nameOf(e.mix));
                   },
                   [this](ScreenTouched const& e) {
                       logTo(_logger, LogLevel::Debug, "event: screen {},{}", e.x, e.y);
                   },
                   [this](AudioMetersChanged const& e) {
                       // All of them, by track. Two of six answered no question
                       // anybody asks of a meter, and this event is already
                       // deduplicated in the driver, so it costs one line per
                       // reading that actually changed rather than one per report.
                       std::string reading;
                       for (auto const knob: AllKnobs)
                           reading += std::format(" {}={}", nameOf(knob), e.levels[indexOf(knob)]);

                       logTo(_logger, LogLevel::Debug, "event: meters{}", reading);
                   },
                   [this](ConnectionChanged const& e) {
                       logTo(_logger, LogLevel::Info, "connection state {}", static_cast<int>(e.state));
                   },
               },
               event);

    // One arm per alternative, and the compiler names any alternative that grows
    // into DeviceEvent without being handled here.
    std::visit(Overloaded {
                   [this](ButtonPressed const& e) { emit buttonPressed(e.button); },
                   [this](KnobPushed const& e) {
                       // Pushing the microphone's knob toggles monitoring, which
                       // is what the Monitor tile does -- through the same call,
                       // so the deck and the panel cannot end up with two answers
                       // to one question.
                       //
                       // Here rather than in QML because three MixerViews exist
                       // at once -- the panel, the desktop mixer, and the
                       // desktop's preview of the panel -- so a handler over
                       // there would toggle monitoring three times per push.
                       if (e.knob == KnobId::Mic)
                           setMicMonitor(!micMonitor());

                       emit knobPushed(e.knob);
                   },
                   [this](KnobTouched const& e) { emit knobTouched(e.knob, e.touch); },
                   [this](KnobVolumeChanged const& e) {
                       // The driver has already written this to the deck, and it
                       // says which mix it wrote to -- so there is nothing to
                       // decide here and nothing to guess. Mirrored into the
                       // interface's copy and announced.
                       auto const mix = static_cast<int>(indexOf(e.mix));
                       auto const knob = static_cast<int>(indexOf(e.knob));
                       rememberLevel(mix, knob, e.volume);
                       emit levelChanged(mix, knob, e.volume);
                       emit knobVolumeChanged(e.knob, e.volume);
                   },
                   [this](ScreenTouched const& e) { emit screenTouched(e.x, e.y, e.phase); },
                   [this](AudioMetersChanged const& e) {
                       QList<int> levels;
                       levels.reserve(static_cast<qsizetype>(e.levels.size()));
                       for (auto const level: e.levels)
                           levels.append(level);
                       emit audioMetersChanged(levels);
                   },
                   [this](ConnectionChanged const& e) { emit connectionStateChanged(e.state); },
               },
               event);
}

} // namespace ax310::app
