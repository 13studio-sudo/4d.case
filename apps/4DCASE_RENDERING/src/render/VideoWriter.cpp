#include "render/VideoWriter.h"
#include "util/Utf8.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#include <vector>

namespace cr {

static std::string hrs(HRESULT hr) { char b[32]; snprintf(b, sizeof b, "0x%08lX", (unsigned long)hr); return b; }

bool VideoWriter::open(const std::string& path, int w, int h, int fps, int mbps, std::string& err) {
    close();
    w_ = w & ~1; h_ = h & ~1; fps_ = fps; frame_ = 0;
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    (void)hr;
    if (FAILED(hr = MFStartup(MF_VERSION))) { err = "MFStartup failed " + hrs(hr); return false; }
    mfStarted_ = true;
    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 2);
    attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    attr->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    IMFSinkWriter* sw = nullptr;
    std::wstring wp = u8path(path).wstring();
    hr = MFCreateSinkWriterFromURL(wp.c_str(), nullptr, attr, &sw);
    attr->Release();
    if (FAILED(hr)) { err = "Cannot create " + path + " " + hrs(hr); return false; }

    IMFMediaType* out = nullptr;
    MFCreateMediaType(&out);
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    out->SetUINT32(MF_MT_AVG_BITRATE, (UINT32)mbps * 1000000u);
    out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    MFSetAttributeSize(out, MF_MT_FRAME_SIZE, w_, h_);
    MFSetAttributeRatio(out, MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    hr = sw->AddStream(out, &stream_);
    out->Release();
    if (FAILED(hr)) { sw->Release(); err = "H.264 encoder rejected the stream " + hrs(hr) + " (size or bitrate?)"; return false; }

    IMFMediaType* in = nullptr;
    MFCreateMediaType(&in);
    in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(in, MF_MT_FRAME_SIZE, w_, h_);
    MFSetAttributeRatio(in, MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(in, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    hr = sw->SetInputMediaType(stream_, in, nullptr);
    in->Release();
    if (FAILED(hr)) { sw->Release(); err = "Input type rejected " + hrs(hr); return false; }
    if (FAILED(hr = sw->BeginWriting())) { sw->Release(); err = "BeginWriting failed " + hrs(hr); return false; }
    writer_ = sw;
    return true;
}

bool VideoWriter::addFrame(const uint8_t* rgba, std::string& err) {
    if (!writer_) { err = "video not open"; return false; }
    IMFSinkWriter* sw = (IMFSinkWriter*)writer_;
    const DWORD stride = w_ * 4, bytes = stride * h_;
    IMFMediaBuffer* buf = nullptr;
    HRESULT hr = MFCreateMemoryBuffer(bytes, &buf);
    if (FAILED(hr)) { err = "buffer " + hrs(hr); return false; }
    BYTE* dst = nullptr;
    buf->Lock(&dst, nullptr, nullptr);
    // RGB32 in MF is BGRA, bottom-up for RGB formats
    for (int y = 0; y < h_; ++y) {
        const uint8_t* s = rgba + (size_t)y * stride;   // source rows may be wider when odd sizes were trimmed
        BYTE* d = dst + (size_t)(h_ - 1 - y) * stride;
        for (int x = 0; x < w_; ++x) { d[x * 4] = s[x * 4 + 2]; d[x * 4 + 1] = s[x * 4 + 1]; d[x * 4 + 2] = s[x * 4]; d[x * 4 + 3] = 255; }
    }
    buf->Unlock();
    buf->SetCurrentLength(bytes);
    IMFSample* smp = nullptr;
    MFCreateSample(&smp);
    smp->AddBuffer(buf);
    const LONGLONG dur = 10000000LL / fps_;
    smp->SetSampleTime(frame_ * dur);
    smp->SetSampleDuration(dur);
    hr = sw->WriteSample(stream_, smp);
    smp->Release(); buf->Release();
    if (FAILED(hr)) { err = "WriteSample " + hrs(hr); return false; }
    ++frame_;
    return true;
}

bool VideoWriter::close() {
    bool ok = true;
    if (writer_) {
        IMFSinkWriter* sw = (IMFSinkWriter*)writer_;
        ok = SUCCEEDED(sw->Finalize());
        sw->Release();
        writer_ = nullptr;
    }
    if (mfStarted_) { MFShutdown(); mfStarted_ = false; }
    return ok;
}

}
