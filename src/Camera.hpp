#pragma once

// stdlib
#include <array>
#include <cstdint>
#include <span>
#include <string>

/// pixyctl — native control of the eMeet Pixy webcam.
///
/// The camera exposes two independent control planes and this class drives both directly, with no
/// external tools: standard UVC pan/tilt/zoom over V4L2 ioctls on \c /dev/video0, and the eMeet
/// proprietary feature set (tracking, gesture, audio, auto-privacy) over the raw HID interface at
/// \c /dev/hidrawN. The HID protocol was reverse-engineered from USB captures; see the byte-level
/// notes in \c Camera.cpp.
namespace pixyctl
{

/// Auto-framing / privacy state, set over HID (group 0x01).
enum class Trackings
{
    Idle,       //> Auto-tracking disabled.
    Track,      //> Follow the subject.
    Privacy,    //> Shutter / privacy.
};

/// On-device audio processing, set over HID (group 0x05).
enum class AudioModes
{
    NoiseCancel,    //> Noise cancellation.
    Live,           //> Live / broadcast.
    Original,       //> Unprocessed.
};

/// Anti-flicker frequency, a standard UVC power_line_frequency control.
enum class Flickers
{
    Off,
    Hz50,
    Hz60,
};

/// A snapshot of the mechanical PTZ state, in human units.
struct Position
{
    int Pan  = 0;    //> degrees, -150..150
    int Tilt = 0;    //> degrees, -90..90
    int Zoom = 0;    //> zoom level, 100..150
};

/// Stateless controller for a single eMeet Pixy.
///
/// Each call opens the relevant device node, performs the operation and closes it again, mirroring
/// how the original shell script shelled out per command. This keeps the controller robust to the
/// camera being unplugged and re-plugged between actions. Every method throws \c std::runtime_error
/// if the device is missing or the kernel rejects the request.
class Camera
{
public:
    explicit Camera(std::string Device = "/dev/video0");

    // --- Mechanical PTZ (UVC / V4L2) -----------------------------------------------------------

    /// Nudge pan/tilt by \c Degrees (sign gives direction), clamped to the mechanical limits.
    void panBy(int Degrees);
    void tiltBy(int Degrees);

    /// Nudge zoom by \c Delta zoom units, clamped to 100..150.
    void zoomBy(int Delta);

    /// Move to an absolute pan/tilt in degrees, or an absolute zoom level, clamped to range.
    void setPan(int Degrees);
    void setTilt(int Degrees);
    void setZoom(int Level);

    /// Return to the home position (pan 0, tilt 0, zoom 100).
    void center();

    /// Read back the current PTZ state.
    Position position() const;

    // --- Proprietary feature set (HID) ---------------------------------------------------------

    void setTracking(Trackings Mode);
    void setGesture(bool On);
    void setAudioMode(AudioModes Mode);

    /// Enable auto-privacy after \c TimeoutSeconds of no subject; 0 disables it.
    void setAutoPrivacy(int TimeoutSeconds);

    // The HID features can also be read back: the short report the vendor app sends after a SET is
    // really a GET, and the device replies with the current value. Each of these sends that GET and
    // decodes the reply, so the UI can show the true state. They throw if the camera does not answer.

    Trackings  tracking() const;
    bool       gesture() const;
    AudioModes audioMode() const;
    int        autoPrivacy() const;    //> timeout in seconds; 0 = disabled

    void setFlicker(Flickers Mode);

    /// Read the current anti-flicker setting. Unlike the HID features above, this is a standard
    /// UVC control and can be queried back, so the UI can reflect the real state on startup.
    Flickers flicker() const;

private:
    std::string mDevice;    //> V4L2 node, e.g. "/dev/video0".

    int  getCtrl(unsigned Id) const;
    void setCtrl(unsigned Id, int Value);

    /// Locate the Pixy's hidraw node by matching HID_NAME in sysfs. Throws if absent.
    std::string findHidraw() const;

    /// Write a HID report: \c Payload is zero-padded to the 32-byte report length and sent as-is
    /// (byte 0 is the report id). A SET is followed by its acknowledging report by the callers.
    void hidSend(std::span<std::uint8_t const> Payload) const;

    /// Send a GET report and return the 32-byte reply. Throws if the camera does not answer in time.
    /// The current value sits at the same byte offset the matching SET carries it.
    std::array<std::uint8_t, 32> hidQuery(std::span<std::uint8_t const> Query) const;
};

}    // namespace pixyctl
