// pixyctl
#include "Camera.hpp"

// stdlib
#include <algorithm>
#include <array>
#include <chrono>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>

// external
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

// --- eMeet Pixy HID protocol (32-byte reports, report id 0x09) -------------------------------------
//
// Decoded from usbmon + tshark captures taken while toggling features in EMEET Studio. Each SET is
// followed ~200ms later by a short acknowledging / query report, exactly as the vendor app does.
//
//   Tracking (group 0x01): 09 01 01 00 00 01 00 01 XX      XX 00=off 01=track 02=privacy;  ACK 09 01 01 01
//   Auto-privacy (0x02):   09 02 01 00 00 04 00 04 XX      XX timeout secs (00=off);       ACK 09 02 01 01
//   Gesture (0x04/0x02):   09 04 02 00 00 02 00 02 02 XX   XX 00=off 01=on;                ACK 09 04 02 01 00 01 00 01 02
//   Audio (group 0x05):    09 05 00 03 00 01 00 01 XX      XX 01=NC 02=live 03=original;   QRY 09 05 00 04
//
// Anti-flicker is a standard UVC control (power_line_frequency), driven over V4L2, not HID.

namespace pixyctl
{

namespace
{

constexpr int UnitsPerDegree = 3600;      //> V4L2 pan/tilt use arc-seconds; 1 deg = 3600.
constexpr int PanLimit       = 540000;    //> +-150 deg, in arc-seconds.
constexpr int TiltLimit      = 324000;    //> +-90 deg.
constexpr int ZoomMin        = 100;
constexpr int ZoomMax        = 150;

constexpr std::size_t   HidReportLength   = 32;
constexpr auto          HidAckDelay       = std::chrono::milliseconds(200);
constexpr std::uint8_t  HidReportId       = 0x09;
constexpr int           HidQueryTimeoutMs = 500;

/// A file descriptor that closes itself. open() failures throw with the device path and errno.
class Fd
{
public:
    Fd(std::string const& Path, int Flags)
    {
        mFd = ::open(Path.c_str(), Flags);
        if (mFd < 0)
            throw std::runtime_error("cannot open " + Path + ": " + std::strerror(errno));
    }

    ~Fd()
    {
        if (mFd >= 0)
            ::close(mFd);
    }

    Fd(Fd const&)            = delete;
    Fd& operator=(Fd const&) = delete;

    int get() const
    {
        return mFd;
    }

private:
    int mFd = -1;
};

/// ioctl wrapper that retries on EINTR and throws a descriptive error otherwise.
void doIoctl(int Fd, unsigned long Request, void* Arg, char const* What)
{
    int Rc = 0;
    do
        Rc = ::ioctl(Fd, Request, Arg);
    while (Rc < 0 && errno == EINTR);

    if (Rc < 0)
        throw std::runtime_error(std::string("ioctl ") + What + " failed: " + std::strerror(errno));
}

std::uint8_t trackingByte(Trackings Mode)
{
    switch (Mode)
    {
    case Trackings::Idle:
        return 0x00;
    case Trackings::Track:
        return 0x01;
    case Trackings::Privacy:
        return 0x02;
    }
    return 0x00;
}

std::uint8_t audioByte(AudioModes Mode)
{
    switch (Mode)
    {
    case AudioModes::NoiseCancel:
        return 0x01;
    case AudioModes::Live:
        return 0x02;
    case AudioModes::Original:
        return 0x03;
    }
    return 0x01;
}

int flickerValue(Flickers Mode)
{
    switch (Mode)
    {
    case Flickers::Off:
        return V4L2_CID_POWER_LINE_FREQUENCY_DISABLED;
    case Flickers::Hz50:
        return V4L2_CID_POWER_LINE_FREQUENCY_50HZ;
    case Flickers::Hz60:
        return V4L2_CID_POWER_LINE_FREQUENCY_60HZ;
    }
    return V4L2_CID_POWER_LINE_FREQUENCY_DISABLED;
}

}    // namespace

Camera::Camera(std::string Device) : mDevice(std::move(Device))
{
}

// --- V4L2 -----------------------------------------------------------------------------------------

int Camera::getCtrl(unsigned Id) const
{
    Fd Device { mDevice, O_RDWR };

    v4l2_control Ctrl {};
    Ctrl.id = Id;
    doIoctl(Device.get(), VIDIOC_G_CTRL, &Ctrl, "VIDIOC_G_CTRL");
    return Ctrl.value;
}

void Camera::setCtrl(unsigned Id, int Value)
{
    Fd Device { mDevice, O_RDWR };

    v4l2_control Ctrl {};
    Ctrl.id    = Id;
    Ctrl.value = Value;
    doIoctl(Device.get(), VIDIOC_S_CTRL, &Ctrl, "VIDIOC_S_CTRL");
}

void Camera::panBy(int Degrees)
{
    int const Target = std::clamp(getCtrl(V4L2_CID_PAN_ABSOLUTE) + Degrees * UnitsPerDegree, -PanLimit, PanLimit);
    setCtrl(V4L2_CID_PAN_ABSOLUTE, Target);
}

void Camera::tiltBy(int Degrees)
{
    int const Target = std::clamp(getCtrl(V4L2_CID_TILT_ABSOLUTE) + Degrees * UnitsPerDegree, -TiltLimit, TiltLimit);
    setCtrl(V4L2_CID_TILT_ABSOLUTE, Target);
}

void Camera::zoomBy(int Delta)
{
    setCtrl(V4L2_CID_ZOOM_ABSOLUTE, std::clamp(getCtrl(V4L2_CID_ZOOM_ABSOLUTE) + Delta, ZoomMin, ZoomMax));
}

void Camera::setPan(int Degrees)
{
    setCtrl(V4L2_CID_PAN_ABSOLUTE, std::clamp(Degrees * UnitsPerDegree, -PanLimit, PanLimit));
}

void Camera::setTilt(int Degrees)
{
    setCtrl(V4L2_CID_TILT_ABSOLUTE, std::clamp(Degrees * UnitsPerDegree, -TiltLimit, TiltLimit));
}

void Camera::setZoom(int Level)
{
    setCtrl(V4L2_CID_ZOOM_ABSOLUTE, std::clamp(Level, ZoomMin, ZoomMax));
}

void Camera::center()
{
    setCtrl(V4L2_CID_PAN_ABSOLUTE, 0);
    setCtrl(V4L2_CID_TILT_ABSOLUTE, 0);
    setCtrl(V4L2_CID_ZOOM_ABSOLUTE, ZoomMin);
}

Position Camera::position() const
{
    return {
        .Pan  = getCtrl(V4L2_CID_PAN_ABSOLUTE) / UnitsPerDegree,
        .Tilt = getCtrl(V4L2_CID_TILT_ABSOLUTE) / UnitsPerDegree,
        .Zoom = getCtrl(V4L2_CID_ZOOM_ABSOLUTE),
    };
}

void Camera::setFlicker(Flickers Mode)
{
    setCtrl(V4L2_CID_POWER_LINE_FREQUENCY, flickerValue(Mode));
}

Flickers Camera::flicker() const
{
    switch (getCtrl(V4L2_CID_POWER_LINE_FREQUENCY))
    {
    case V4L2_CID_POWER_LINE_FREQUENCY_50HZ:
        return Flickers::Hz50;
    case V4L2_CID_POWER_LINE_FREQUENCY_60HZ:
        return Flickers::Hz60;
    default:
        return Flickers::Off;
    }
}

// --- HID ------------------------------------------------------------------------------------------

std::string Camera::findHidraw() const
{
    std::filesystem::path const Base { "/sys/class/hidraw" };
    if (std::filesystem::exists(Base))
    {
        for (auto const& Entry : std::filesystem::directory_iterator(Base))
        {
            std::ifstream Uevent { Entry.path() / "device" / "uevent" };
            for (std::string Line; std::getline(Uevent, Line);)
            {
                if (!Line.starts_with("HID_NAME="))
                    continue;
                if (Line.find("EMEET") != std::string::npos && Line.find("PIXY") != std::string::npos)
                    return "/dev/" + Entry.path().filename().string();
            }
        }
    }
    throw std::runtime_error("eMeet Pixy HID device not found (is the camera connected?)");
}

void Camera::hidSend(std::span<std::uint8_t const> Payload) const
{
    std::array<std::uint8_t, HidReportLength> Report {};
    std::copy_n(Payload.begin(), std::min(Payload.size(), Report.size()), Report.begin());

    Fd Device { findHidraw(), O_RDWR };

    ssize_t const Written = ::write(Device.get(), Report.data(), Report.size());
    if (Written != static_cast<ssize_t>(Report.size()))
        throw std::runtime_error(std::string("HID write failed: ") + std::strerror(errno));
}

std::array<std::uint8_t, HidReportLength> Camera::hidQuery(std::span<std::uint8_t const> Query) const
{
    Fd Device { findHidraw(), O_RDWR | O_NONBLOCK };

    // Discard any input reports already queued so the read below returns the reply to *our* query.
    std::array<std::uint8_t, 64> Scratch {};
    for (pollfd Pfd { Device.get(), POLLIN, 0 }; ::poll(&Pfd, 1, 0) > 0;)
        if (::read(Device.get(), Scratch.data(), Scratch.size()) <= 0)
            break;

    std::array<std::uint8_t, HidReportLength> Report {};
    std::copy_n(Query.begin(), std::min(Query.size(), Report.size()), Report.begin());
    if (::write(Device.get(), Report.data(), Report.size()) != static_cast<ssize_t>(Report.size()))
        throw std::runtime_error(std::string("HID query write failed: ") + std::strerror(errno));

    pollfd Pfd { Device.get(), POLLIN, 0 };
    if (::poll(&Pfd, 1, HidQueryTimeoutMs) <= 0)
        throw std::runtime_error("HID query timed out (no response from camera)");

    std::array<std::uint8_t, 64> Response {};
    ssize_t const Got = ::read(Device.get(), Response.data(), Response.size());
    if (Got < static_cast<ssize_t>(HidReportLength))
        throw std::runtime_error("HID query returned a short response");

    std::array<std::uint8_t, HidReportLength> Out {};
    std::copy_n(Response.begin(), HidReportLength, Out.begin());
    return Out;
}

void Camera::setTracking(Trackings Mode)
{
    std::array<std::uint8_t, 9> const Set { HidReportId, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, trackingByte(Mode) };
    std::array<std::uint8_t, 4> const Ack { HidReportId, 0x01, 0x01, 0x01 };
    hidSend(Set);
    std::this_thread::sleep_for(HidAckDelay);
    hidSend(Ack);
}

void Camera::setGesture(bool On)
{
    std::array<std::uint8_t, 10> const Set { HidReportId, 0x04, 0x02, 0x00, 0x00,
                                             0x02,        0x00, 0x02, 0x02, static_cast<std::uint8_t>(On ? 0x01 : 0x00) };
    std::array<std::uint8_t, 9> const  Ack { HidReportId, 0x04, 0x02, 0x01, 0x00, 0x01, 0x00, 0x01, 0x02 };
    hidSend(Set);
    std::this_thread::sleep_for(HidAckDelay);
    hidSend(Ack);
}

void Camera::setAudioMode(AudioModes Mode)
{
    std::array<std::uint8_t, 9> const Set { HidReportId, 0x05, 0x00, 0x03, 0x00, 0x01, 0x00, 0x01, audioByte(Mode) };
    std::array<std::uint8_t, 4> const Query { HidReportId, 0x05, 0x00, 0x04 };
    hidSend(Set);
    std::this_thread::sleep_for(HidAckDelay);
    hidSend(Query);
}

void Camera::setAutoPrivacy(int TimeoutSeconds)
{
    auto const Seconds = static_cast<std::uint8_t>(std::clamp(TimeoutSeconds, 0, 255));

    std::array<std::uint8_t, 9> const Set { HidReportId, 0x02, 0x01, 0x00, 0x00, 0x04, 0x00, 0x04, Seconds };
    std::array<std::uint8_t, 4> const Ack { HidReportId, 0x02, 0x01, 0x01 };
    hidSend(Set);
    std::this_thread::sleep_for(HidAckDelay);
    hidSend(Ack);
}

// The GET reports mirror the SETs with byte 3 flipped to the "read" variant; the device answers
// with the current value at the same offset the SET carries it (offset 8, or 9 for gesture). The
// offsets were confirmed by capturing replies while cycling each feature.

Trackings Camera::tracking() const
{
    std::array<std::uint8_t, 4> const Query { HidReportId, 0x01, 0x01, 0x01 };
    switch (hidQuery(Query)[8])
    {
    case 0x01:
        return Trackings::Track;
    case 0x02:
        return Trackings::Privacy;
    default:
        return Trackings::Idle;
    }
}

bool Camera::gesture() const
{
    std::array<std::uint8_t, 9> const Query { HidReportId, 0x04, 0x02, 0x01, 0x00, 0x01, 0x00, 0x01, 0x02 };
    return hidQuery(Query)[9] != 0x00;
}

AudioModes Camera::audioMode() const
{
    std::array<std::uint8_t, 4> const Query { HidReportId, 0x05, 0x00, 0x04 };
    switch (hidQuery(Query)[8])
    {
    case 0x02:
        return AudioModes::Live;
    case 0x03:
        return AudioModes::Original;
    default:
        return AudioModes::NoiseCancel;
    }
}

int Camera::autoPrivacy() const
{
    std::array<std::uint8_t, 4> const Query { HidReportId, 0x02, 0x01, 0x01 };
    return hidQuery(Query)[8];
}

}    // namespace pixyctl
