// Windows AAC/M4A decoding through Media Foundation. No JUCE here (header name clashes).
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <vector>
bool decodeWithMediaFoundation (const wchar_t* path, std::vector<float>& out, int& channels, int& rate) {
  if (FAILED (MFStartup (MF_VERSION))) return false;
  IMFSourceReader* r = nullptr; IMFMediaType* type = nullptr; const DWORD stream = (DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM;
  if (SUCCEEDED (MFCreateSourceReaderFromURL (path, nullptr, &r))) {
    MFCreateMediaType (&type); type->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio); type->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);
    r->SetCurrentMediaType (stream, nullptr, type); type->Release(); type = nullptr;
    if (SUCCEEDED (r->GetCurrentMediaType (stream, &type))) {
      UINT32 c = 0, sr = 0; type->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &c); type->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
      channels = (int) c; rate = (int) sr; type->Release();
      for (;;) {
        DWORD flags = 0; IMFSample* sample = nullptr;
        if (FAILED (r->ReadSample (stream, 0, nullptr, &flags, nullptr, &sample))) break;
        if (sample) { IMFMediaBuffer* buf = nullptr; sample->ConvertToContiguousBuffer (&buf); BYTE* data = nullptr; DWORD bytes = 0;
          if (buf && SUCCEEDED (buf->Lock (&data, nullptr, &bytes))) { auto* f = (const float*) data; out.insert (out.end(), f, f + bytes / 4); buf->Unlock(); }
          if (buf) buf->Release(); sample->Release(); }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
      }
    }
    r->Release();
  }
  MFShutdown(); return ! out.empty() && channels > 0;
}
