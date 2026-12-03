#include "ImageIO.h"
#include "../tools/PngWrite.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace cf {
namespace {

std::wstring hrText(HRESULT hr) {
    wchar_t buf[64];
    std::swprintf(buf, 64, L"0x%08X", unsigned(hr));
    return buf;
}

bool guidEquals(const GUID& a, const GUID& b) { return IsEqualGUID(a, b); }

IWICImagingFactory* createFactory() {
    IWICImagingFactory* factory = nullptr;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&factory));
    return factory;
}

} // namespace

ImageLoadResult loadImageFile(const std::wstring& path, Image& out) {
    ImageLoadResult res;
    IWICImagingFactory* factory = createFactory();
    if (!factory) {
        res.error = L"Windows Imaging Component is not available.";
        return res;
    }

    IWICBitmapDecoder* decoder = nullptr;
    HRESULT hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                    WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) {
        factory->Release();
        res.error = L"Could not open image (" + hrText(hr) + L").";
        return res;
    }

    IWICBitmapFrameDecode* frame = nullptr;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) {
        decoder->Release();
        factory->Release();
        res.error = L"Could not read the first image frame (" + hrText(hr) + L").";
        return res;
    }

    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);
    WICPixelFormatGUID srcFormat{};
    frame->GetPixelFormat(&srcFormat);

    const bool sixteen =
        guidEquals(srcFormat, GUID_WICPixelFormat48bppRGB) ||
        guidEquals(srcFormat, GUID_WICPixelFormat64bppRGBA) ||
        guidEquals(srcFormat, GUID_WICPixelFormat64bppBGRA) ||
        guidEquals(srcFormat, GUID_WICPixelFormat64bppPRGBA) ||
        guidEquals(srcFormat, GUID_WICPixelFormat64bppPBGRA);

    IWICFormatConverter* conv = nullptr;
    hr = factory->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr)) {
        hr = conv->Initialize(frame,
                              sixteen ? GUID_WICPixelFormat64bppRGBA
                                      : GUID_WICPixelFormat32bppRGBA,
                              WICBitmapDitherTypeNone, nullptr, 0.0,
                              WICBitmapPaletteTypeCustom);
    }
    if (FAILED(hr) || !conv) {
        if (conv) conv->Release();
        frame->Release();
        decoder->Release();
        factory->Release();
        res.error = L"Unsupported image pixel format (" + hrText(hr) + L").";
        return res;
    }

    const int channels = 4;
    const int bytesPerSample = sixteen ? 2 : 1;
    const UINT stride = w * channels * bytesPerSample;
    std::vector<uint8_t> pixels(size_t(stride) * h);
    hr = conv->CopyPixels(nullptr, stride, UINT(pixels.size()), pixels.data());
    conv->Release();
    frame->Release();
    decoder->Release();
    factory->Release();
    if (FAILED(hr)) {
        res.error = L"Could not decode image data (" + hrText(hr) + L").";
        return res;
    }

    out.resize(int(w), int(h), PixelFormat::F32);
    if (sixteen) {
        const uint16_t* p = reinterpret_cast<const uint16_t*>(pixels.data());
        const float inv = 1.0f / 65535.0f;
        for (int y = 0; y < int(h); ++y) {
            for (int x = 0; x < int(w); ++x) {
                size_t i = (size_t(y) * w + x) * 4;
                out.set(x, y, {p[i] * inv, p[i + 1] * inv, p[i + 2] * inv, p[i + 3] * inv});
            }
        }
    } else {
        const float inv = 1.0f / 255.0f;
        for (int y = 0; y < int(h); ++y) {
            for (int x = 0; x < int(w); ++x) {
                size_t i = (size_t(y) * w + x) * 4;
                out.set(x, y, {pixels[i] * inv, pixels[i + 1] * inv,
                               pixels[i + 2] * inv, pixels[i + 3] * inv});
            }
        }
    }

    res.ok = true;
    res.sixteenBit = sixteen;
    return res;
}

bool saveImageFile(const std::wstring& path, const Image& img, bool forceJpeg,
                   std::wstring& error) {
    if (img.empty()) {
        error = L"Image is empty.";
        return false;
    }
    bool jpeg = forceJpeg;
    std::wstring ext = path;
    std::transform(ext.begin(), ext.end(), ext.begin(), towlower);
    if (ext.size() >= 4 && ext.substr(ext.size() - 4) == L".jpg") jpeg = true;

    IWICImagingFactory* factory = createFactory();
    if (!factory) {
        error = L"Windows Imaging Component is not available.";
        return false;
    }
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* props = nullptr;
    HRESULT hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
    if (SUCCEEDED(hr)) {
        hr = factory->CreateEncoder(jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng,
                                    nullptr, &encoder);
    }
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, &props);
    if (SUCCEEDED(hr)) hr = frame->Initialize(props);
    if (SUCCEEDED(hr)) hr = frame->SetSize(UINT(img.width), UINT(img.height));

    const int bpp = jpeg ? 3 : 4;
    WICPixelFormatGUID fmt = jpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&fmt);

    // The encoder may negotiate the format: honour whichever it reports back.
    const bool wantRGBA = IsEqualGUID(fmt, GUID_WICPixelFormat32bppRGBA);
    std::vector<uint8_t> data;
    if (SUCCEEDED(hr)) {
        data.resize(size_t(img.width) * img.height * bpp);
        for (int y = 0; y < img.height; ++y) {
            for (int x = 0; x < img.width; ++x) {
                Vec4 c = img.get(x, y);
                uint8_t r = Image::toU8(c.r);
                uint8_t g = Image::toU8(c.g);
                uint8_t b = Image::toU8(c.b);
                uint8_t a = Image::toU8(c.a);
                size_t i = (size_t(y) * img.width + x) * bpp;
                if (jpeg) {
                    data[i + 0] = b; data[i + 1] = g; data[i + 2] = r;
                } else if (wantRGBA) {
                    data[i + 0] = r; data[i + 1] = g; data[i + 2] = b; data[i + 3] = a;
                } else {
                    data[i + 0] = b; data[i + 1] = g; data[i + 2] = r; data[i + 3] = a;
                }
            }
        }
        const UINT stride = UINT(size_t(img.width) * bpp);
        hr = frame->WritePixels(UINT(img.height), stride, UINT(data.size()), data.data());
    }
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();

    if (props) props->Release();
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    factory->Release();

    if (FAILED(hr)) {
        error = L"Could not save image (" + hrText(hr) + L").";
        return false;
    }
    return true;
}

bool savePng16File(const std::wstring& path, const Image& img, std::wstring& error) {
    // Our own writer is used so the file really keeps 16 bits per channel.
    if (!writePng16W(path, img)) {
        error = L"Could not write 16-bit PNG.";
        return false;
    }
    return true;
}

} // namespace cf
