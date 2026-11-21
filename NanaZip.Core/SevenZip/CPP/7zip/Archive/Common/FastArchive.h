// FastArchive.h

#ifndef ZIP7_INC_FAST_ARCHIVE_H
#define ZIP7_INC_FAST_ARCHIVE_H

#include "../../../Common/MyString.h"

#include "../../Common/StreamObjects.h"
#include "../../Common/StreamUtils.h"

#include "../../ICoder.h"
#include "../../IStream.h"

#include "DummyOutStream.h"

namespace NArchive {
namespace NFastArchive {

/* Fast archiving: store already compressed files without compression.

   A file is stored when its extension is in the built-in list of already
   compressed formats, or when five content samples (head, 25%, 50%, 75%
   and tail) can not be compressed at all. The size gate and the
   conservative fallback make a wrong decision cheap: it only wastes CPU,
   it never loses much compression ratio. */

const UInt64 kMinSize = (UInt64)1 << 20;
const size_t kSampleSize = 1 << 14;
const unsigned kNumSamples = 5;

inline bool IsIncompressibleRatio(
    UInt64 packedSize, size_t unpackSize)
{
  return packedSize * 10 >= (UInt64)unpackSize * 9;
}

inline bool IsStoreExtension(const UString &name,
    const UStringVector &userExts, bool userExtsDefined)
{
  const int slashPos = name.ReverseFind_PathSepar();
  const int dotPos = name.ReverseFind_Dot();
  if (dotPos <= slashPos || dotPos + 1 >= (int)name.Len())
    return false;
  const wchar_t *ext = name.Ptr((unsigned)(dotPos + 1));

  if (userExtsDefined)
  {
    FOR_VECTOR (i, userExts)
      if (StringsAreEqualNoCase_Ascii(ext, userExts[i]))
        return true;
    return false;
  }

  static const char * const exts[] =
  {
    // Video
    "mp4", "m4v", "mov", "3gp", "3g2", "mkv", "webm", "avi", "wmv",
    "flv", "f4v", "mpg", "mpeg", "mpe", "m2ts", "mts", "vob",
    "rm", "rmvb", "asf", "ogv",
    // Audio
    "mp3", "aac", "m4a", "flac", "ogg", "oga", "opus", "wma",
    "ape", "wv", "tta", "dts", "ac3", "mka", "amr",
    // Image
    "jpg", "jpeg", "jpe", "jfif", "jp2", "jpx",
    "png", "webp", "gif", "avif", "heic", "heif",
    // Single stream compressed data
    "gz", "tgz", "xz", "txz", "bz2", "tbz", "tbz2",
    "zst", "zstd", "lz4", "lzma", "z", "lz"
  };

  for (unsigned i = 0; i < Z7_ARRAY_SIZE(exts); i++)
    if (StringsAreEqualNoCase_Ascii(ext, exts[i]))
      return true;
  return false;
}

inline bool IsValidExtension(const UString &ext)
{
  if (ext.IsEmpty() || ext.Len() > 16)
    return false;
  for (unsigned i = 0; i < ext.Len(); i++)
  {
    const wchar_t c = ext[i];
    if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z')
        || (c >= L'0' && c <= L'9')))
      return false;
  }
  return true;
}

inline bool ParseExtensions(const UString &s,
    UStringVector &exts)
{
  exts.Clear();
  UString token;
  for (unsigned i = 0;; i++)
  {
    if (i == s.Len() || s[i] == L',' || s[i] == L';'
        || s[i] == L' ' || s[i] == L'\t'
        || s[i] == L'\r' || s[i] == L'\n')
    {
      if (!token.IsEmpty())
      {
        if (!IsValidExtension(token))
          return false;
        exts.Add(token);
        token.Empty();
      }
      if (i == s.Len())
        break;
    }
    else
      token.Add_Char(s[i]);
  }
  return exts.Size() <= 256;
}

inline HRESULT GetPackedSize(ICompressCoder *deflate,
    const Byte *data, size_t size, UInt64 &packedSize)
{
  CBufInStream *inStreamSpec = new CBufInStream;
  inStreamSpec->Init(data, size);
  CMyComPtr<ISequentialInStream> inStream = inStreamSpec;

  CDummyOutStream *outStreamSpec = new CDummyOutStream;
  outStreamSpec->Init();
  CMyComPtr<ISequentialOutStream> outStream = outStreamSpec;

  const HRESULT res = deflate->Code(inStream, outStream, NULL, NULL, NULL);
  packedSize = outStreamSpec->GetSize();
  return res;
}

inline HRESULT CheckContent(IInStream *stream, UInt64 fileSize,
    ICompressCoder *deflate, bool &isStore)
{
  isStore = false;
  CByteBuffer buf;
  buf.Alloc(kSampleSize);

  const UInt64 quarter = fileSize / 4;

  for (unsigned i = 0; i < kNumSamples; i++)
  {
    UInt64 offset = (i + 1 == kNumSamples) ?
        fileSize - kSampleSize :
        quarter * i;
    if (offset + kSampleSize > fileSize)
      offset = fileSize - kSampleSize;

    /* A read error in the sniff pass must not abort the update. The normal
       compression pass will report such an error. */
    if (InStream_SeekSet(stream, offset) != S_OK)
      return S_OK;
    size_t size = kSampleSize;
    if (ReadStream(stream, buf, &size) != S_OK || size < 64)
      return S_OK;

    UInt64 packedSize;
    if (GetPackedSize(deflate, buf, size, packedSize) != S_OK)
      return S_OK;
    if (!IsIncompressibleRatio(packedSize, size))
      return S_OK; // any compressible sample rejects the Store decision
  }

  isStore = true;
  return S_OK;
}

}}

#endif
