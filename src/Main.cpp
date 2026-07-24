// pixyctl — a system-tray front-end for the eMeet Pixy webcam. It builds an SNI tray icon with
// sdtray and drives the camera natively through the Camera class (V4L2 + HID), replacing the
// original cam_ptz.sh shell script.

// stdlib
#include <csignal>
#include <cstdio>
#include <exception>
#include <functional>
#include <string>

// pixyctl
#include "Camera.hpp"

// sdtray
#include "sdtray/Tray.hpp"

namespace
{

sdtray::Tray* GTray = nullptr;

void onSignal(int)
{
    if (GTray != nullptr)
        GTray->stop();
}

/// Run a camera action, surfacing any failure (camera unplugged, permission denied, ...) as a
/// desktop notification instead of letting the exception escape the sd-bus dispatch.
void guarded(sdtray::Tray& Tray, std::function<void()> Action)
{
    try
    {
        Action();
    }
    catch (std::exception const& Error)
    {
        Tray.notify("Pixy error", Error.what(), sdtray::Icon::fromTheme("dialog-error"), 4000);
    }
}

}    // namespace

int main()
{
    pixyctl::Camera Camera;
    sdtray::Tray    Tray { "pixyctl" };
    GTray = &Tray;

    Tray.setCategory(sdtray::Categories::Hardware)
        .setTitle("eMeet Pixy")
        .setIcon(sdtray::Icon::fromTheme("camera-web"))
        .setToolTip("eMeet Pixy", "PTZ and feature control");

    // Left-click reports the current position; the wheel zooms.
    Tray.onActivate(
        [&Camera, &Tray]
        {
            guarded(
                Tray,
                [&]
                {
                    pixyctl::Position const P = Camera.position();
                    Tray.notify(
                        "eMeet Pixy",
                        "pan " + std::to_string(P.Pan) + "°, tilt " + std::to_string(P.Tilt) + "°, zoom "
                            + std::to_string(P.Zoom),
                        sdtray::Icon::fromTheme("camera-web"),
                        3000
                    );
                }
            );
        }
    );
    Tray.onScroll(
        [&Camera, &Tray](int Delta, sdtray::Orientations)
        { guarded(Tray, [&] { Camera.zoomBy(Delta > 0 ? 10 : -10); }); }
    );

    sdtray::MenuItem& Menu = Tray.menu();

    // --- Movement -----------------------------------------------------------------------------
    sdtray::MenuItem& Move = Menu.submenu("Move").icon(sdtray::Icon::fromTheme("input-gaming"));
    Move.item("Left").icon(sdtray::Icon::fromTheme("go-previous")).onClick([&] { guarded(Tray, [&] { Camera.panBy(-10); }); });
    Move.item("Right").icon(sdtray::Icon::fromTheme("go-next")).onClick([&] { guarded(Tray, [&] { Camera.panBy(10); }); });
    Move.item("Up").icon(sdtray::Icon::fromTheme("go-up")).onClick([&] { guarded(Tray, [&] { Camera.tiltBy(10); }); });
    Move.item("Down").icon(sdtray::Icon::fromTheme("go-down")).onClick([&] { guarded(Tray, [&] { Camera.tiltBy(-10); }); });
    Move.separator();
    Move.item("Center").icon(sdtray::Icon::fromTheme("go-home")).onClick([&] { guarded(Tray, [&] { Camera.center(); }); });

    // --- Zoom ---------------------------------------------------------------------------------
    sdtray::MenuItem& Zoom = Menu.submenu("Zoom").icon(sdtray::Icon::fromTheme("zoom-fit-best"));
    Zoom.item("Zoom in").icon(sdtray::Icon::fromTheme("zoom-in")).onClick([&] { guarded(Tray, [&] { Camera.zoomBy(10); }); });
    Zoom.item("Zoom out").icon(sdtray::Icon::fromTheme("zoom-out")).onClick([&] { guarded(Tray, [&] { Camera.zoomBy(-10); }); });

    Menu.separator();

    // --- Tracking (radio group 1) -------------------------------------------------------------
    sdtray::MenuItem& Track = Menu.submenu("Tracking").icon(sdtray::Icon::fromTheme("view-preview"));
    sdtray::MenuItem& TrackIdle    = Track.item("Idle").radioGroup(1).checked(true).onClick([&] { guarded(Tray, [&] { Camera.setTracking(pixyctl::Trackings::Idle); }); });
    sdtray::MenuItem& TrackTrack   = Track.item("Track").radioGroup(1).onClick([&] { guarded(Tray, [&] { Camera.setTracking(pixyctl::Trackings::Track); }); });
    sdtray::MenuItem& TrackPrivacy = Track.item("Privacy").radioGroup(1).onClick([&] { guarded(Tray, [&] { Camera.setTracking(pixyctl::Trackings::Privacy); }); });

    // --- Gesture control (checkbox) -----------------------------------------------------------
    sdtray::MenuItem& Gesture = Menu.item("Gesture control").icon(sdtray::Icon::fromTheme("input-touchpad")).checkable();
    Gesture.onClick([&] { guarded(Tray, [&] { Camera.setGesture(Gesture.isChecked()); }); });

    // --- Audio mode (radio group 2) -----------------------------------------------------------
    sdtray::MenuItem& Audio = Menu.submenu("Audio").icon(sdtray::Icon::fromTheme("audio-input-microphone"));
    sdtray::MenuItem& AudioNc   = Audio.item("Noise cancel").radioGroup(2).checked(true).onClick([&] { guarded(Tray, [&] { Camera.setAudioMode(pixyctl::AudioModes::NoiseCancel); }); });
    sdtray::MenuItem& AudioLive = Audio.item("Live").radioGroup(2).onClick([&] { guarded(Tray, [&] { Camera.setAudioMode(pixyctl::AudioModes::Live); }); });
    sdtray::MenuItem& AudioOrig = Audio.item("Original").radioGroup(2).onClick([&] { guarded(Tray, [&] { Camera.setAudioMode(pixyctl::AudioModes::Original); }); });

    // --- Auto-privacy (radio group 3) ---------------------------------------------------------
    sdtray::MenuItem& Privacy = Menu.submenu("Auto-privacy").icon(sdtray::Icon::fromTheme("security-high"));
    sdtray::MenuItem& PrivOff = Privacy.item("Off").radioGroup(3).checked(true).onClick([&] { guarded(Tray, [&] { Camera.setAutoPrivacy(0); }); });
    sdtray::MenuItem& Priv10  = Privacy.item("10 s").radioGroup(3).onClick([&] { guarded(Tray, [&] { Camera.setAutoPrivacy(10); }); });
    sdtray::MenuItem& Priv30  = Privacy.item("30 s").radioGroup(3).onClick([&] { guarded(Tray, [&] { Camera.setAutoPrivacy(30); }); });
    sdtray::MenuItem& Priv60  = Privacy.item("60 s").radioGroup(3).onClick([&] { guarded(Tray, [&] { Camera.setAutoPrivacy(60); }); });

    // --- Anti-flicker (radio group 4) ---------------------------------------------------------
    sdtray::MenuItem& Flicker = Menu.submenu("Anti-flicker").icon(sdtray::Icon::fromTheme("preferences-desktop-display"));
    sdtray::MenuItem& FlickerOff  = Flicker.item("Off").radioGroup(4).checked(true).onClick([&] { guarded(Tray, [&] { Camera.setFlicker(pixyctl::Flickers::Off); }); });
    sdtray::MenuItem& FlickerHz50 = Flicker.item("50 Hz").radioGroup(4).onClick([&] { guarded(Tray, [&] { Camera.setFlicker(pixyctl::Flickers::Hz50); }); });
    sdtray::MenuItem& FlickerHz60 = Flicker.item("60 Hz").radioGroup(4).onClick([&] { guarded(Tray, [&] { Camera.setFlicker(pixyctl::Flickers::Hz60); }); });

    // --- Reflect the camera's real state on startup -------------------------------------------
    // Each group is read back from the device (HID GET reports, plus V4L2 for flicker) and the
    // matching entry is ticked. Each read is guarded on its own: if the camera can't be reached
    // that group silently keeps its default rather than nagging with an error notification.
    auto reflect = [](std::function<void()> Read)
    {
        try
        {
            Read();
        }
        catch (std::exception const&)
        {
        }
    };

    reflect(
        [&]
        {
            switch (Camera.tracking())
            {
            case pixyctl::Trackings::Track:
                TrackIdle.checked(false);
                TrackTrack.checked(true);
                break;
            case pixyctl::Trackings::Privacy:
                TrackIdle.checked(false);
                TrackPrivacy.checked(true);
                break;
            case pixyctl::Trackings::Idle:
                break;
            }
        }
    );

    reflect([&] { Gesture.checked(Camera.gesture()); });

    reflect(
        [&]
        {
            switch (Camera.audioMode())
            {
            case pixyctl::AudioModes::Live:
                AudioNc.checked(false);
                AudioLive.checked(true);
                break;
            case pixyctl::AudioModes::Original:
                AudioNc.checked(false);
                AudioOrig.checked(true);
                break;
            case pixyctl::AudioModes::NoiseCancel:
                break;
            }
        }
    );

    reflect(
        [&]
        {
            switch (Camera.autoPrivacy())
            {
            case 10:
                PrivOff.checked(false);
                Priv10.checked(true);
                break;
            case 30:
                PrivOff.checked(false);
                Priv30.checked(true);
                break;
            case 60:
                PrivOff.checked(false);
                Priv60.checked(true);
                break;
            default:
                break;    // 0 (off) or a non-preset value keeps the Off default
            }
        }
    );

    reflect(
        [&]
        {
            switch (Camera.flicker())
            {
            case pixyctl::Flickers::Hz50:
                FlickerOff.checked(false);
                FlickerHz50.checked(true);
                break;
            case pixyctl::Flickers::Hz60:
                FlickerOff.checked(false);
                FlickerHz60.checked(true);
                break;
            case pixyctl::Flickers::Off:
                break;
            }
        }
    );

    Menu.separator();

    // --- Status / quit ------------------------------------------------------------------------
    Menu.item("Status").icon(sdtray::Icon::fromTheme("dialog-information"))
        .onClick(
            [&Camera, &Tray]
            {
                guarded(
                    Tray,
                    [&]
                    {
                        pixyctl::Position const P = Camera.position();
                        Tray.notify(
                            "eMeet Pixy status",
                            "pan " + std::to_string(P.Pan) + "°, tilt " + std::to_string(P.Tilt) + "°, zoom "
                                + std::to_string(P.Zoom),
                            sdtray::Icon::fromTheme("camera-web"),
                            4000
                        );
                    }
                );
            }
        );
    Menu.item("Quit").icon(sdtray::Icon::fromTheme("application-exit")).onClick([&Tray] { Tray.stop(); });

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    std::puts("pixyctl tray running, Ctrl-C to exit");
    Tray.run();
    std::puts("bye");
}
