/*
 * PROJECT:    NanaZip
 * FILE:       NanaZip.Codecs.Archive.Zfs.cpp
 * PURPOSE:    Implementation for ZFS file system image readonly support
 *
 * LICENSE:    The MIT License
 *
 * MAINTAINER: MouriNaruto (Kenji.Mouri@outlook.com)
 */

#include "NanaZip.Codecs.h"

#include "NanaZip.Codecs.SevenZipWrapper.h"
#include "NanaZip.Codecs.Specification.Zfs.h"

#include <Mile.Helpers.CppBase.h>
#include <Mile.Mobility.Utilities.FixedInteger.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    // Win32 time epoch is 00:00:00, January 1 1601.
    // UNIX time epoch is 00:00:00, January 1 1970.
    // There are 11644473600 seconds between these two epochs.
    const std::uint64_t g_SecondsBetweenWin32AndUnix = 11644473600ULL;
    const std::uint64_t g_TicksPerSecond = 10000000ULL;

    const std::uint32_t g_MaximumGangDepth = 8;
    const std::uint32_t g_MaximumDirectoryDepth = 256;
    const std::uint32_t g_MaximumDatasetDepth = 64;
    const std::uint32_t g_MaximumItems = 1U << 20;
    const std::uint32_t g_MaximumZapChunksPerEntry = 256;
    const std::size_t g_MaximumMetadataCacheEntries = 64;

    // Inline system attributes in ZPL 5 dnode bonus buffers.
    const std::uint8_t g_SaBonusType = 44;
    const std::uint32_t g_SaMagic = 0x002F505AU;

    bool TryConvertUnixTimeToFileTime(
        std::uint64_t Seconds,
        std::uint64_t Nanoseconds,
        PFILETIME OutFileTime)
    {
        if (!OutFileTime)
        {
            return false;
        }

        MO_UINT64 TotalSeconds = 0;
        MO_UINT64 BaseTicks = 0;
        MO_UINT64 FinalTicks = 0;
        if (!::MoMileFixedIntegerCheckedAddition64(
            &TotalSeconds,
            MO_FALSE,
            Seconds,
            g_SecondsBetweenWin32AndUnix) ||
            !::MoMileFixedIntegerCheckedMultiplication64(
                &BaseTicks,
                MO_FALSE,
                TotalSeconds,
                g_TicksPerSecond) ||
            !::MoMileFixedIntegerCheckedAddition64(
                &FinalTicks,
                MO_FALSE,
                BaseTicks,
                Nanoseconds / 100ULL))
        {
            return false;
        }

        OutFileTime->dwLowDateTime = static_cast<DWORD>(FinalTicks);
        OutFileTime->dwHighDateTime = static_cast<DWORD>(FinalTicks >> 32);
        return true;
    }

    bool IsValidUtf8Component(
        std::string const& Name)
    {
        if (Name.empty() || Name == "." || Name == "..")
        {
            return false;
        }

        const std::size_t Length = Name.size();
        std::size_t Index = 0;
        while (Index < Length)
        {
            std::uint8_t Byte0 = static_cast<std::uint8_t>(Name[Index]);
            if (0 == Byte0 || '/' == Byte0 || '\\' == Byte0)
            {
                return false;
            }

            if (Byte0 < 0x80)
            {
                ++Index;
            }
            else if (Byte0 >= 0xC2 && Byte0 <= 0xDF)
            {
                if (Index + 1 >= Length)
                {
                    return false;
                }
                std::uint8_t Byte1 = static_cast<std::uint8_t>(Name[Index + 1]);
                if (0x80 != (Byte1 & 0xC0))
                {
                    return false;
                }
                Index += 2;
            }
            else if (Byte0 >= 0xE0 && Byte0 <= 0xEF)
            {
                if (Index + 2 >= Length)
                {
                    return false;
                }
                std::uint8_t Byte1 = static_cast<std::uint8_t>(Name[Index + 1]);
                std::uint8_t Byte2 = static_cast<std::uint8_t>(Name[Index + 2]);
                if (0x80 != (Byte1 & 0xC0) || 0x80 != (Byte2 & 0xC0))
                {
                    return false;
                }
                if ((0xE0 == Byte0 && Byte1 < 0xA0) ||
                    (0xED == Byte0 && Byte1 >= 0xA0))
                {
                    return false;
                }
                Index += 3;
            }
            else if (Byte0 >= 0xF0 && Byte0 <= 0xF4)
            {
                if (Index + 3 >= Length)
                {
                    return false;
                }
                std::uint8_t Byte1 = static_cast<std::uint8_t>(Name[Index + 1]);
                std::uint8_t Byte2 = static_cast<std::uint8_t>(Name[Index + 2]);
                std::uint8_t Byte3 = static_cast<std::uint8_t>(Name[Index + 3]);
                if (0x80 != (Byte1 & 0xC0) ||
                    0x80 != (Byte2 & 0xC0) ||
                    0x80 != (Byte3 & 0xC0))
                {
                    return false;
                }
                if ((0xF0 == Byte0 && Byte1 < 0x90) ||
                    (0xF4 == Byte0 && Byte1 >= 0x90))
                {
                    return false;
                }
                Index += 4;
            }
            else
            {
                return false;
            }
        }

        return true;
    }

    const std::uint32_t g_Sha256Constants[64] =
    {
        0x428A2F98U, 0x71374491U, 0xB5C0FBCFU, 0xE9B5DBA5U,
        0x3956C25BU, 0x59F111F1U, 0x923F82A4U, 0xAB1C5ED5U,
        0xD807AA98U, 0x12835B01U, 0x243185BEU, 0x550C7DC3U,
        0x72BE5D74U, 0x80DEB1FEU, 0x9BDC06A7U, 0xC19BF174U,
        0xE49B69C1U, 0xEFBE4786U, 0x0FC19DC6U, 0x240CA1CCU,
        0x2DE92C6FU, 0x4A7484AAU, 0x5CB0A9DCU, 0x76F988DAU,
        0x983E5152U, 0xA831C66DU, 0xB00327C8U, 0xBF597FC7U,
        0xC6E00BF3U, 0xD5A79147U, 0x06CA6351U, 0x14292967U,
        0x27B70A85U, 0x2E1B2138U, 0x4D2C6DFCU, 0x53380D13U,
        0x650A7354U, 0x766A0ABBU, 0x81C2C92EU, 0x92722C85U,
        0xA2BFE8A1U, 0xA81A664BU, 0xC24B8B70U, 0xC76C51A3U,
        0xD192E819U, 0xD6990624U, 0xF40E3585U, 0x106AA070U,
        0x19A4C116U, 0x1E376C08U, 0x2748774CU, 0x34B0BCB5U,
        0x391C0CB3U, 0x4ED8AA4AU, 0x5B9CCA4FU, 0x682E6FF3U,
        0x748F82EEU, 0x78A5636FU, 0x84C87814U, 0x8CC70208U,
        0x90BEFFFAU, 0xA4506CEBU, 0xBEF9A3F7U, 0xC67178F2U,
    };

    inline std::uint32_t RotateRight32(
        std::uint32_t Value,
        std::uint32_t Shift)
    {
        return (Value >> Shift) | (Value << (32U - Shift));
    }

    void Sha256TransformBlock(
        PMO_UINT32 State,
        const std::uint8_t* Block)
    {
        std::uint32_t Schedule[64] = {};
        for (std::size_t i = 0; i < 16; ++i)
        {
            Schedule[i] = ::MoMileFixedIntegerReadBigEndian32(Block + (i * 4));
        }

        for (std::size_t i = 16; i < 64; ++i)
        {
            std::uint32_t S0 =
                RotateRight32(Schedule[i - 15], 7) ^
                RotateRight32(Schedule[i - 15], 18) ^
                (Schedule[i - 15] >> 3);
            std::uint32_t S1 =
                RotateRight32(Schedule[i - 2], 17) ^
                RotateRight32(Schedule[i - 2], 19) ^
                (Schedule[i - 2] >> 10);
            Schedule[i] = Schedule[i - 16] + S0 + Schedule[i - 7] + S1;
        }

        std::uint32_t A = State[0];
        std::uint32_t B = State[1];
        std::uint32_t C = State[2];
        std::uint32_t D = State[3];
        std::uint32_t E = State[4];
        std::uint32_t F = State[5];
        std::uint32_t G = State[6];
        std::uint32_t H = State[7];

        for (std::size_t i = 0; i < 64; ++i)
        {
            std::uint32_t Sigma1 =
                RotateRight32(E, 6) ^
                RotateRight32(E, 11) ^
                RotateRight32(E, 25);
            std::uint32_t Ch = (E & F) ^ ((~E) & G);
            std::uint32_t Temp1 =
                H + Sigma1 + Ch + g_Sha256Constants[i] + Schedule[i];
            std::uint32_t Sigma0 =
                RotateRight32(A, 2) ^
                RotateRight32(A, 13) ^
                RotateRight32(A, 22);
            std::uint32_t Maj = (A & B) ^ (A & C) ^ (B & C);
            std::uint32_t Temp2 = Sigma0 + Maj;

            H = G;
            G = F;
            F = E;
            E = D + Temp1;
            D = C;
            C = B;
            B = A;
            A = Temp1 + Temp2;
        }

        State[0] += A;
        State[1] += B;
        State[2] += C;
        State[3] += D;
        State[4] += E;
        State[5] += F;
        State[6] += G;
        State[7] += H;
    }

    void ComputeSha256Words(
        const std::uint8_t* Data,
        std::size_t Size,
        PMO_UINT64 OutWords)
    {
        MO_UINT32 State[8] =
        {
            0x6A09E667U, 0xBB67AE85U, 0x3C6EF372U, 0xA54FF53AU,
            0x510E527FU, 0x9B05688CU, 0x1F83D9ABU, 0x5BE0CD19U,
        };

        std::size_t Offset = 0;
        while (Offset + 64 <= Size)
        {
            Sha256TransformBlock(State, Data + Offset);
            Offset += 64;
        }

        std::uint8_t Tail[128] = {};
        std::size_t Remainder = Size - Offset;
        if (Remainder > 0)
        {
            std::memcpy(Tail, Data + Offset, Remainder);
        }
        Tail[Remainder] = 0x80;

        std::size_t PaddedBytes = (Remainder < 56) ? 64U : 128U;
        std::uint64_t BitLength = static_cast<std::uint64_t>(Size) * 8ULL;
        for (std::size_t i = 0; i < 8; ++i)
        {
            Tail[PaddedBytes - 1 - i] =
                static_cast<std::uint8_t>(BitLength >> (i * 8));
        }

        Sha256TransformBlock(State, Tail);
        if (128U == PaddedBytes)
        {
            Sha256TransformBlock(State, Tail + 64);
        }

        for (std::size_t i = 0; i < 4; ++i)
        {
            OutWords[i] =
                (static_cast<MO_UINT64>(State[i * 2]) << 32) |
                static_cast<MO_UINT64>(State[i * 2 + 1]);
        }
    }

    void WriteHostEndian64(
        PMO_UINT8 Destination,
        std::uint64_t Value,
        bool IsBigEndian)
    {
        if (IsBigEndian)
        {
            for (std::size_t i = 0; i < 8; ++i)
            {
                Destination[7 - i] = static_cast<MO_UINT8>(Value >> (i * 8));
            }
        }
        else
        {
            for (std::size_t i = 0; i < 8; ++i)
            {
                Destination[i] = static_cast<MO_UINT8>(Value >> (i * 8));
            }
        }
    }

    bool DecompressLzjb(
        const std::uint8_t* Source,
        std::size_t SourceSize,
        PMO_UINT8 Destination,
        std::size_t DestinationSize)
    {
        const std::uint32_t MatchBits = 6;
        const std::uint32_t MatchMinimum = 3;
        const std::uint32_t OffsetMask = (1U << (16U - MatchBits)) - 1U;

        std::size_t SrcPos = 0;
        std::size_t DstPos = 0;
        std::uint8_t CopyMap = 0;
        std::uint32_t CopyMask = 1U << 7;

        while (DstPos < DestinationSize)
        {
            CopyMask <<= 1;
            if (CopyMask == (1U << 8))
            {
                if (SrcPos >= SourceSize)
                {
                    return false;
                }
                CopyMask = 1U;
                CopyMap = Source[SrcPos++];
            }

            if (0 != (CopyMap & CopyMask))
            {
                if (SrcPos + 2 > SourceSize)
                {
                    return false;
                }

                std::uint32_t Byte0 = Source[SrcPos];
                std::uint32_t Byte1 = Source[SrcPos + 1];
                SrcPos += 2;

                std::size_t MatchLength =
                    (Byte0 >> (8U - MatchBits)) + MatchMinimum;
                std::size_t MatchOffset =
                    ((Byte0 << 8) | Byte1) & OffsetMask;
                if (0 == MatchOffset || MatchOffset > DstPos)
                {
                    return false;
                }

                std::size_t CopyPosition = DstPos - MatchOffset;
                while (MatchLength > 0 && DstPos < DestinationSize)
                {
                    Destination[DstPos++] = Destination[CopyPosition++];
                    --MatchLength;
                }
            }
            else
            {
                if (SrcPos >= SourceSize)
                {
                    return false;
                }
                Destination[DstPos++] = Source[SrcPos++];
            }
        }

        return true;
    }

    struct PropertyItem
    {
        PROPID Property;
        VARTYPE Type;
    };

    const PropertyItem g_ArchivePropertyItems[] =
    {
        { SevenZipArchiveFileSystem, VT_BSTR },
        { SevenZipArchiveVolumeName, VT_BSTR },
        { SevenZipArchivePhysicalSize, VT_UI8 },
        { SevenZipArchiveFreeSpace, VT_UI8 },
        { SevenZipArchiveModifiedTime, VT_FILETIME },
        { SevenZipArchiveUnpackVersion, VT_UI8 },
    };

    const std::size_t g_ArchivePropertyItemsCount =
        sizeof(g_ArchivePropertyItems) / sizeof(*g_ArchivePropertyItems);

    const PropertyItem g_PropertyItems[] =
    {
        { SevenZipArchivePath, VT_BSTR },
        { SevenZipArchiveIsDirectory, VT_BOOL },
        { SevenZipArchiveSize, VT_UI8 },
        { SevenZipArchivePackSize, VT_UI8 },
        { SevenZipArchiveCreationTime, VT_FILETIME },
        { SevenZipArchiveAccessTime, VT_FILETIME },
        { SevenZipArchiveModifiedTime, VT_FILETIME },
        { SevenZipArchiveMetadataChangedTime, VT_FILETIME },
        { SevenZipArchivePosixAttributes, VT_UI4 },
        { SevenZipArchiveSymbolicLink, VT_BSTR },
        { SevenZipArchiveLinks, VT_UI8 },
        { SevenZipArchiveInode, VT_UI8 },
        { SevenZipArchiveUserId, VT_UI4 },
        { SevenZipArchiveGroupId, VT_UI4 },
    };

    const std::size_t g_PropertyItemsCount =
        sizeof(g_PropertyItems) / sizeof(*g_PropertyItems);

    struct ParsedDnode
    {
        bool IsBigEndian = false;
        ZFS_DNODE_PHYS Raw = {};
    };

    struct ParsedBlockPointer
    {
        ZFS_DVA Dva[ZFS_BLOCK_POINTER_MAX_DVAS] = {};
        ZFS_BLOCK_POINTER_PROPERTIES Properties = {};
        std::uint64_t BirthTransactionGroup = 0;
        std::uint64_t FillCount = 0;
        ZFS_ZIO_CHECKSUM DecodedChecksum = {};
        ZFS_ZIO_CHECKSUM RawChecksum = {};
    };

    struct LabelConfigInfo
    {
        bool Valid = false;
        std::string PoolName;
        std::string TopVdevType;
        std::uint64_t Version = 0;
        std::uint64_t PoolState = 0;
        std::uint64_t LabelTransactionGroup = 0;
        std::uint64_t PoolGuid = 0;
        std::uint64_t TopGuid = 0;
        std::uint64_t LeafGuid = 0;
        std::uint64_t TopVdevId = 0;
        std::uint64_t Ashift = ZFS_SECTOR_SHIFT;
        std::uint64_t AllocatableSize = 0;
    };

    struct ZapAttribute
    {
        std::string Name;
        std::uint8_t IntegerSize = 8;
        std::vector<std::uint64_t> Integers;
        std::string RawBytes;
    };

    // SA attribute IDs and layout numbers are local to each ZPL object set.
    struct SaTables
    {
        struct Attribute
        {
            std::string Name;
            std::uint16_t Size;
        };
        std::unordered_map<std::uint64_t, Attribute> Registry;
        std::unordered_map<std::string, std::vector<std::uint64_t>> Layouts;
    };

    struct ZfsArchiveItem
    {
        std::string Path;
        bool IsDirectory = false;
        bool IsSymbolicLink = false;
        bool HasDataDnode = false;
        std::uint64_t Size = 0;
        std::uint64_t PackSize = 0;
        std::uint64_t Inode = 0;
        std::uint64_t Links = 1;
        std::uint32_t Mode = 0;
        std::uint32_t UserId = 0;
        std::uint32_t GroupId = 0;
        bool HasAccessTime = false;
        bool HasModifiedTime = false;
        bool HasChangeTime = false;
        bool HasCreationTime = false;
        FILETIME AccessTime = {};
        FILETIME ModifiedTime = {};
        FILETIME ChangeTime = {};
        FILETIME CreationTime = {};
        std::string SymbolicLinkTarget;
        ParsedDnode DataDnode;
    };
}

namespace NanaZip::Codecs::Archive
{
    struct Zfs : public Mile::ComObject<Zfs, IInArchive>
    {
    private:

        IInStream* m_FileStream = nullptr;
        bool m_IsInitialized = false;
        std::uint64_t m_PoolVersion = 0;
        std::uint64_t m_PhysicalSize = 0;
        std::uint64_t m_AllocatableSize = 0;
        std::uint64_t m_FreeSpace = 0;
        bool m_HasFreeSpace = false;
        bool m_HasModifiedTime = false;
        FILETIME m_ModifiedTime = {};
        std::string m_VolumeName;
        std::uint32_t m_LocalTopVdevId = 0;
        std::vector<ZfsArchiveItem> m_Items;
        std::unordered_set<std::string> m_DirectoryPaths;
        std::unordered_map<std::uint64_t, std::vector<std::uint8_t>>
            m_BlockCache;

    private:

        static std::uint8_t ReadUInt8(
            const void* BaseAddress)
        {
            return ::MoMileFixedIntegerRead8(BaseAddress);
        }

        static std::uint16_t ReadUInt16(
            const void* BaseAddress,
            bool IsBigEndian)
        {
            return IsBigEndian
                ? ::MoMileFixedIntegerReadBigEndian16(BaseAddress)
                : ::MoMileFixedIntegerReadLittleEndian16(BaseAddress);
        }

        static std::uint32_t ReadUInt32(
            const void* BaseAddress,
            bool IsBigEndian)
        {
            return IsBigEndian
                ? ::MoMileFixedIntegerReadBigEndian32(BaseAddress)
                : ::MoMileFixedIntegerReadLittleEndian32(BaseAddress);
        }

        static std::uint64_t ReadUInt64(
            const void* BaseAddress,
            bool IsBigEndian)
        {
            return IsBigEndian
                ? ::MoMileFixedIntegerReadBigEndian64(BaseAddress)
                : ::MoMileFixedIntegerReadLittleEndian64(BaseAddress);
        }

        static std::int8_t ReadInt8(
            const void* BaseAddress)
        {
            return static_cast<std::int8_t>(
                ::MoMileFixedIntegerRead8(BaseAddress));
        }

        static std::int16_t ReadInt16(
            const void* BaseAddress,
            bool IsBigEndian)
        {
            return static_cast<std::int16_t>(
                Zfs::ReadUInt16(BaseAddress, IsBigEndian));
        }

        static std::int32_t ReadInt32(
            const void* BaseAddress,
            bool IsBigEndian)
        {
            return static_cast<std::int32_t>(
                Zfs::ReadUInt32(BaseAddress, IsBigEndian));
        }

        static std::int64_t ReadInt64(
            const void* BaseAddress,
            bool IsBigEndian)
        {
            return static_cast<std::int64_t>(
                Zfs::ReadUInt64(BaseAddress, IsBigEndian));
        }

        static std::uint32_t ReadXdrUInt32(
            const void* BaseAddress)
        {
            return ::MoMileFixedIntegerReadBigEndian32(BaseAddress);
        }

        static std::uint64_t ReadXdrUInt64(
            const void* BaseAddress)
        {
            return ::MoMileFixedIntegerReadBigEndian64(BaseAddress);
        }

        HRESULT ReadFileStream(
            std::uint64_t Offset,
            PVOID Buffer,
            std::size_t BytesToRead)
        {
            if (!this->m_FileStream)
            {
                return S_FALSE;
            }
            if (0 == BytesToRead)
            {
                return S_OK;
            }
            if (Offset > static_cast<std::uint64_t>(MO_INT64_MAX))
            {
                return S_FALSE;
            }

            HRESULT hr = this->m_FileStream->Seek(
                static_cast<INT64>(Offset),
                STREAM_SEEK_SET,
                nullptr);
            if (FAILED(hr))
            {
                return hr;
            }

            std::size_t TotalBytesRead = 0;
            HRESULT Result = ::NanaZipCodecsReadInputStream(
                this->m_FileStream,
                Buffer,
                BytesToRead,
                &TotalBytesRead);
            if (FAILED(Result))
            {
                return Result;
            }

            return (TotalBytesRead == BytesToRead) ? S_OK : S_FALSE;
        }

        static HRESULT WriteSequentialStream(
            ISequentialOutStream* Stream,
            const void* Data,
            std::size_t Size)
        {
            const std::uint8_t* Current =
                static_cast<const std::uint8_t*>(Data);
            std::size_t Remaining = Size;
            while (Remaining > 0)
            {
                UINT32 RequestSize = static_cast<UINT32>(
                    (std::min)(
                        Remaining,
                        static_cast<std::size_t>(1U << 20)));
                UINT32 Processed = 0;
                HRESULT hr = Stream->Write(Current, RequestSize, &Processed);
                if (FAILED(hr))
                {
                    return hr;
                }
                if (0 == Processed)
                {
                    return E_FAIL;
                }
                Current += Processed;
                Remaining -= Processed;
            }
            return S_OK;
        }

        static ParsedBlockPointer DecodeBlockPointer(
            ZFS_BLOCK_POINTER const& RawPointer,
            bool ParentIsBigEndian)
        {
            ParsedBlockPointer Result;
            for (std::size_t i = 0; i < ZFS_BLOCK_POINTER_MAX_DVAS; ++i)
            {
                Result.Dva[i].Word0.Value = Zfs::ReadUInt64(
                    &RawPointer.Dva[i].Word0.Value,
                    ParentIsBigEndian);
                Result.Dva[i].Word1.Value = Zfs::ReadUInt64(
                    &RawPointer.Dva[i].Word1.Value,
                    ParentIsBigEndian);
            }
            Result.Properties.Value = Zfs::ReadUInt64(
                &RawPointer.Properties.Value,
                ParentIsBigEndian);
            Result.BirthTransactionGroup = Zfs::ReadUInt64(
                &RawPointer.BirthTransactionGroup,
                ParentIsBigEndian);
            Result.FillCount = Zfs::ReadUInt64(
                &RawPointer.FillCount,
                ParentIsBigEndian);
            Result.RawChecksum = RawPointer.Checksum;
            for (std::size_t i = 0; i < 4; ++i)
            {
                Result.DecodedChecksum.Words[i] = Zfs::ReadUInt64(
                    &RawPointer.Checksum.Words[i],
                    ParentIsBigEndian);
            }
            return Result;
        }

        static bool IsHoleBlockPointer(
            ParsedBlockPointer const& Pointer)
        {
            return 0 == Pointer.Dva[0].Word0.Information.AllocatedSize;
        }

        static bool VerifyBlockChecksum(
            const std::uint8_t* Data,
            std::size_t Size,
            std::uint8_t ChecksumType,
            bool DataIsBigEndian,
            ZFS_ZIO_CHECKSUM const& DecodedExpected,
            ZFS_ZIO_CHECKSUM const& RawExpected)
        {
            if (ZFS_CHECKSUM_OFF == ChecksumType)
            {
                return true;
            }

            if (ZFS_CHECKSUM_ON == ChecksumType ||
                ZFS_CHECKSUM_ZILOG == ChecksumType ||
                ZFS_CHECKSUM_FLETCHER_2 == ChecksumType)
            {
                if (0 != (Size % 16U))
                {
                    return false;
                }
                std::uint64_t A0 = 0;
                std::uint64_t A1 = 0;
                std::uint64_t B0 = 0;
                std::uint64_t B1 = 0;
                for (std::size_t Pos = 0; Pos < Size; Pos += 16U)
                {
                    A0 += Zfs::ReadUInt64(Data + Pos, DataIsBigEndian);
                    A1 += Zfs::ReadUInt64(Data + Pos + 8U, DataIsBigEndian);
                    B0 += A0;
                    B1 += A1;
                }
                return A0 == DecodedExpected.Words[0] &&
                    A1 == DecodedExpected.Words[1] &&
                    B0 == DecodedExpected.Words[2] &&
                    B1 == DecodedExpected.Words[3];
            }

            if (ZFS_CHECKSUM_FLETCHER_4 == ChecksumType)
            {
                if (0 != (Size % 4U))
                {
                    return false;
                }
                std::uint64_t A = 0;
                std::uint64_t B = 0;
                std::uint64_t C = 0;
                std::uint64_t D = 0;
                for (std::size_t Pos = 0; Pos < Size; Pos += 4U)
                {
                    A += Zfs::ReadUInt32(Data + Pos, DataIsBigEndian);
                    B += A;
                    C += B;
                    D += C;
                }
                return A == DecodedExpected.Words[0] &&
                    B == DecodedExpected.Words[1] &&
                    C == DecodedExpected.Words[2] &&
                    D == DecodedExpected.Words[3];
            }

            if (ZFS_CHECKSUM_LABEL == ChecksumType ||
                ZFS_CHECKSUM_GANG_HEADER == ChecksumType ||
                ZFS_CHECKSUM_SHA256 == ChecksumType)
            {
                MO_UINT64 Words[4] = {};
                ComputeSha256Words(Data, Size, Words);
                if (Words[0] == DecodedExpected.Words[0] &&
                    Words[1] == DecodedExpected.Words[1] &&
                    Words[2] == DecodedExpected.Words[2] &&
                    Words[3] == DecodedExpected.Words[3])
                {
                    return true;
                }

                for (std::size_t i = 0; i < 4; ++i)
                {
                    if (Words[i] != ::MoMileFixedIntegerReadBigEndian64(
                        &RawExpected.Words[i]))
                    {
                        return false;
                    }
                }
                return true;
            }

            return false;
        }

        static bool VerifySelfChecksummingSha256Block(
            const std::uint8_t* Block,
            std::size_t BlockSize,
            std::uint64_t SeedOffsetPrimary,
            std::uint64_t SeedOffsetAlternate,
            PMO_BOOL OutIsBigEndian)
        {
            if (BlockSize < sizeof(ZFS_ZIO_BLOCK_TAIL))
            {
                return false;
            }

            const std::size_t TailOffset =
                BlockSize - sizeof(ZFS_ZIO_BLOCK_TAIL);
            ZFS_ZIO_BLOCK_TAIL RawTail = {};
            std::memcpy(&RawTail, Block + TailOffset, sizeof(RawTail));

            bool TailIsBigEndian = false;
            if (ZFS_ZIO_BLOCK_TAIL_MAGIC ==
                ::MoMileFixedIntegerReadLittleEndian64(&RawTail.Magic))
            {
                TailIsBigEndian = false;
            }
            else if (ZFS_ZIO_BLOCK_TAIL_MAGIC ==
                ::MoMileFixedIntegerReadBigEndian64(&RawTail.Magic))
            {
                TailIsBigEndian = true;
            }
            else
            {
                return false;
            }

            ZFS_ZIO_CHECKSUM DecodedExpected = {};
            for (std::size_t i = 0; i < 4; ++i)
            {
                DecodedExpected.Words[i] = Zfs::ReadUInt64(
                    &RawTail.Checksum.Words[i],
                    TailIsBigEndian);
            }

            std::vector<std::uint8_t> Scratch(Block, Block + BlockSize);
            const std::uint64_t Seeds[2] =
            {
                SeedOffsetPrimary,
                SeedOffsetAlternate,
            };

            for (std::size_t s = 0; s < 2; ++s)
            {
                if (1 == s && SeedOffsetAlternate == SeedOffsetPrimary)
                {
                    break;
                }

                std::memset(
                    Scratch.data() + TailOffset + sizeof(MO_UINT64),
                    0,
                    sizeof(ZFS_ZIO_CHECKSUM));
                WriteHostEndian64(
                    Scratch.data() + TailOffset + sizeof(MO_UINT64),
                    Seeds[s],
                    TailIsBigEndian);

                if (Zfs::VerifyBlockChecksum(
                    Scratch.data(),
                    Scratch.size(),
                    ZFS_CHECKSUM_SHA256,
                    TailIsBigEndian,
                    DecodedExpected,
                    RawTail.Checksum))
                {
                    if (OutIsBigEndian)
                    {
                        *OutIsBigEndian = TailIsBigEndian ? MO_TRUE : MO_FALSE;
                    }
                    return true;
                }
            }

            return false;
        }

        static bool ReadXdrString(
            const std::uint8_t* Data,
            std::size_t Size,
            std::size_t& InOutOffset,
            std::string& OutString)
        {
            if (InOutOffset + sizeof(MO_UINT32) > Size)
            {
                return false;
            }

            std::uint32_t Length = Zfs::ReadXdrUInt32(Data + InOutOffset);
            InOutOffset += sizeof(MO_UINT32);

            std::size_t PaddedLength =
                (static_cast<std::size_t>(Length) + 3U) &
                ~static_cast<std::size_t>(3U);
            if (Length > Size || PaddedLength > Size - InOutOffset)
            {
                return false;
            }

            OutString.assign(
                reinterpret_cast<const char*>(Data + InOutOffset),
                Length);
            InOutOffset += PaddedLength;
            return true;
        }

        static bool ParseXdrNvlist(
            const std::uint8_t* Data,
            std::size_t Size,
            std::size_t& InOutOffset,
            bool IsVdevTreeNode,
            std::uint32_t Depth,
            LabelConfigInfo& InOutInfo)
        {
            if (Depth > 16U || InOutOffset + 8U > Size)
            {
                return false;
            }

            std::uint32_t NvlVersion = Zfs::ReadXdrUInt32(Data + InOutOffset);
            InOutOffset += 8U;
            if (0 != NvlVersion)
            {
                return false;
            }

            for (;;)
            {
                if (InOutOffset + 8U > Size)
                {
                    return false;
                }

                std::uint32_t EncodedSize =
                    Zfs::ReadXdrUInt32(Data + InOutOffset);
                std::uint32_t DecodedSize =
                    Zfs::ReadXdrUInt32(Data + InOutOffset + 4U);
                if (0 == EncodedSize && 0 == DecodedSize)
                {
                    InOutOffset += 8U;
                    return true;
                }

                if (EncodedSize < 16U ||
                    0 != (EncodedSize & 3U) ||
                    EncodedSize > Size - InOutOffset)
                {
                    return false;
                }

                const std::size_t PairEnd = InOutOffset + EncodedSize;
                std::size_t Cursor = InOutOffset + 8U;

                std::string Key;
                if (!Zfs::ReadXdrString(Data, PairEnd, Cursor, Key) ||
                    Cursor + 8U > PairEnd)
                {
                    return false;
                }

                std::uint32_t DataType = Zfs::ReadXdrUInt32(Data + Cursor);
                std::uint32_t ElementCount =
                    Zfs::ReadXdrUInt32(Data + Cursor + 4U);
                Cursor += 8U;

                if (ZFS_NVPAIR_DATA_TYPE_UINT64 == DataType &&
                    1U == ElementCount &&
                    Cursor + 8U <= PairEnd)
                {
                    std::uint64_t Value = Zfs::ReadXdrUInt64(Data + Cursor);
                    if (!IsVdevTreeNode)
                    {
                        if ("version" == Key)
                        {
                            InOutInfo.Version = Value;
                        }
                        else if ("state" == Key)
                        {
                            InOutInfo.PoolState = Value;
                        }
                        else if ("txg" == Key)
                        {
                            InOutInfo.LabelTransactionGroup = Value;
                        }
                        else if ("pool_guid" == Key)
                        {
                            InOutInfo.PoolGuid = Value;
                        }
                        else if ("top_guid" == Key)
                        {
                            InOutInfo.TopGuid = Value;
                        }
                        else if ("guid" == Key)
                        {
                            InOutInfo.LeafGuid = Value;
                        }
                    }
                    else if (1U == Depth)
                    {
                        if ("id" == Key)
                        {
                            InOutInfo.TopVdevId = Value;
                        }
                        else if ("ashift" == Key)
                        {
                            InOutInfo.Ashift = Value;
                        }
                        else if ("asize" == Key)
                        {
                            InOutInfo.AllocatableSize = Value;
                        }
                    }
                }
                else if (ZFS_NVPAIR_DATA_TYPE_STRING == DataType &&
                    1U == ElementCount)
                {
                    std::string Value;
                    if (!Zfs::ReadXdrString(Data, PairEnd, Cursor, Value))
                    {
                        return false;
                    }
                    if (!IsVdevTreeNode && "name" == Key)
                    {
                        InOutInfo.PoolName = Value;
                    }
                    else if (IsVdevTreeNode && 1U == Depth && "type" == Key)
                    {
                        InOutInfo.TopVdevType = Value;
                    }
                }
                else if (ZFS_NVPAIR_DATA_TYPE_NVLIST == DataType &&
                    1U == ElementCount)
                {
                    bool NextIsVdevTree =
                        IsVdevTreeNode || ("vdev_tree" == Key);
                    std::uint32_t NextDepth =
                        NextIsVdevTree ? (Depth + 1U) : Depth;
                    if (!Zfs::ParseXdrNvlist(
                        Data,
                        PairEnd,
                        Cursor,
                        NextIsVdevTree,
                        NextDepth,
                        InOutInfo))
                    {
                        return false;
                    }
                }

                InOutOffset = PairEnd;
            }
        }

        static bool ParsePackedNvlistBuffer(
            const std::uint8_t* Buffer,
            std::size_t BufferSize,
            LabelConfigInfo& OutInfo)
        {
            OutInfo = LabelConfigInfo();
            if (BufferSize < sizeof(ZFS_NVLIST_HEADER) + 16U)
            {
                return false;
            }

            ZFS_NVLIST_HEADER Header = {};
            std::memcpy(&Header, Buffer, sizeof(Header));
            if (ZFS_NVLIST_ENCODE_XDR != Header.Encoding)
            {
                return false;
            }

            std::size_t Offset = sizeof(ZFS_NVLIST_HEADER);
            if (!Zfs::ParseXdrNvlist(
                Buffer,
                BufferSize,
                Offset,
                false,
                0,
                OutInfo))
            {
                return false;
            }

            OutInfo.Valid = (0 != OutInfo.Version);
            return OutInfo.Valid;
        }

        bool ReadRawDataFromDva(
            ZFS_DVA const& Dva,
            std::size_t ExpectedPhysicalBytes,
            std::uint32_t GangDepth,
            std::vector<std::uint8_t>& OutRawBytes)
        {
            if (GangDepth > g_MaximumGangDepth)
            {
                return false;
            }

            if (0 == Dva.Word0.Information.AllocatedSize ||
                Dva.Word0.Information.Vdev != this->m_LocalTopVdevId)
            {
                return false;
            }

            MO_UINT64 SpaOffset = 0;
            MO_UINT64 PhysicalOffset = 0;
            if (!::MoMileFixedIntegerCheckedMultiplication64(
                &SpaOffset,
                MO_FALSE,
                Dva.Word1.Information.Offset,
                ZFS_SECTOR_SIZE) ||
                !::MoMileFixedIntegerCheckedAddition64(
                    &PhysicalOffset,
                    MO_FALSE,
                    SpaOffset,
                    ZFS_VDEV_DATA_OFFSET))
            {
                return false;
            }

            if (0 == Dva.Word1.Information.Gang)
            {
                OutRawBytes.resize(ExpectedPhysicalBytes);
                return S_OK == this->ReadFileStream(
                    PhysicalOffset,
                    OutRawBytes.data(),
                    ExpectedPhysicalBytes);
            }

            std::uint8_t GangBuffer[ZFS_GANG_BLOCK_SIZE] = {};
            if (S_OK != this->ReadFileStream(
                PhysicalOffset,
                GangBuffer,
                sizeof(GangBuffer)))
            {
                return false;
            }

            MO_BOOL GangIsBigEndian = MO_FALSE;
            if (!Zfs::VerifySelfChecksummingSha256Block(
                GangBuffer,
                sizeof(GangBuffer),
                SpaOffset,
                PhysicalOffset,
                &GangIsBigEndian))
            {
                return false;
            }

            ZFS_GANG_BLOCK_HEADER GangHeader = {};
            std::memcpy(&GangHeader, GangBuffer, sizeof(GangHeader));

            OutRawBytes.clear();
            OutRawBytes.reserve(ExpectedPhysicalBytes);

            for (std::size_t i = 0; i < ZFS_GANG_BLOCK_POINTER_COUNT; ++i)
            {
                ParsedBlockPointer ChildBp = Zfs::DecodeBlockPointer(
                    GangHeader.BlockPointers[i],
                    MO_FALSE != GangIsBigEndian);
                if (Zfs::IsHoleBlockPointer(ChildBp))
                {
                    continue;
                }

                std::size_t ChildPhysicalBytes =
                    (static_cast<std::size_t>(
                        ChildBp.Properties.Information.PhysicalSize) + 1U) *
                    ZFS_SECTOR_SIZE;
                if (ChildPhysicalBytes > ZFS_MAXIMUM_BLOCK_SIZE)
                {
                    return false;
                }

                bool ChildOk = false;
                std::vector<std::uint8_t> ChildBytes;
                bool ChildIsBigEndian = (ZFS_BLOCK_ENDIAN_BIG ==
                    ChildBp.Properties.Information.Endian);

                for (std::size_t d = 0; d < ZFS_BLOCK_POINTER_MAX_DVAS; ++d)
                {
                    if (!this->ReadRawDataFromDva(
                        ChildBp.Dva[d],
                        ChildPhysicalBytes,
                        GangDepth + 1U,
                        ChildBytes))
                    {
                        continue;
                    }

                    if (!Zfs::VerifyBlockChecksum(
                        ChildBytes.data(),
                        ChildBytes.size(),
                         static_cast<std::uint8_t>(
                            ChildBp.Properties.Information.Checksum),
                        ChildIsBigEndian,
                        ChildBp.DecodedChecksum,
                        ChildBp.RawChecksum))
                    {
                        continue;
                    }

                    ChildOk = true;
                    break;
                }

                if (!ChildOk)
                {
                    return false;
                }

                OutRawBytes.insert(
                    OutRawBytes.end(),
                    ChildBytes.begin(),
                    ChildBytes.end());
            }

            return OutRawBytes.size() >= ExpectedPhysicalBytes;
        }

        bool ReadBlockFromPointer(
            ParsedBlockPointer const& Pointer,
            bool CacheableMetadata,
            std::vector<std::uint8_t>& OutLogicalBytes,
            PMO_BOOL OutBlockIsBigEndian)
        {
            std::size_t LogicalBytes =
                (static_cast<std::size_t>(
                    Pointer.Properties.Information.LogicalSize) + 1U) *
                ZFS_SECTOR_SIZE;
            std::size_t PhysicalBytes =
                (static_cast<std::size_t>(
                    Pointer.Properties.Information.PhysicalSize) + 1U) *
                ZFS_SECTOR_SIZE;
            if (LogicalBytes > ZFS_MAXIMUM_BLOCK_SIZE ||
                PhysicalBytes > ZFS_MAXIMUM_BLOCK_SIZE ||
                PhysicalBytes > LogicalBytes)
            {
                return false;
            }

            bool TargetIsBigEndian = (ZFS_BLOCK_ENDIAN_BIG ==
                Pointer.Properties.Information.Endian);
            if (OutBlockIsBigEndian)
            {
                *OutBlockIsBigEndian = TargetIsBigEndian ? MO_TRUE : MO_FALSE;
            }

            if (Zfs::IsHoleBlockPointer(Pointer))
            {
                OutLogicalBytes.assign(LogicalBytes, 0);
                return true;
            }

            std::uint64_t CacheKey = 0;
            bool HasCacheKey = false;
            if (CacheableMetadata &&
                0 == Pointer.Dva[0].Word1.Information.Gang &&
                Pointer.Dva[0].Word0.Information.Vdev == this->m_LocalTopVdevId)
            {
                CacheKey =
                    (static_cast<std::uint64_t>(
                        Pointer.Properties.Information.LogicalSize) << 48) |
                    (Pointer.Dva[0].Word1.Information.Offset &
                        0x0000FFFFFFFFFFFFULL);
                HasCacheKey = true;
                auto Found = this->m_BlockCache.find(CacheKey);
                if (Found != this->m_BlockCache.end())
                {
                    OutLogicalBytes = Found->second;
                    return true;
                }
            }

            std::uint8_t Compression = static_cast<std::uint8_t>(
                Pointer.Properties.Information.Compression);
            std::uint8_t Checksum = static_cast<std::uint8_t>(
                Pointer.Properties.Information.Checksum);

            std::vector<std::uint8_t> RawBytes;
            bool ReadSuccess = false;
            for (std::size_t d = 0; d < ZFS_BLOCK_POINTER_MAX_DVAS; ++d)
            {
                if (!this->ReadRawDataFromDva(
                    Pointer.Dva[d],
                    PhysicalBytes,
                    0,
                    RawBytes))
                {
                    continue;
                }

                if (!Zfs::VerifyBlockChecksum(
                    RawBytes.data(),
                    PhysicalBytes,
                    Checksum,
                    TargetIsBigEndian,
                    Pointer.DecodedChecksum,
                    Pointer.RawChecksum))
                {
                    continue;
                }

                ReadSuccess = true;
                break;
            }

            if (!ReadSuccess)
            {
                return false;
            }

            if (ZFS_COMPRESSION_OFF == Compression)
            {
                if (PhysicalBytes != LogicalBytes)
                {
                    return false;
                }
                RawBytes.resize(LogicalBytes);
                OutLogicalBytes = std::move(RawBytes);
            }
            else if (ZFS_COMPRESSION_ON == Compression ||
                ZFS_COMPRESSION_LZJB == Compression)
            {
                OutLogicalBytes.assign(LogicalBytes, 0);
                if (!DecompressLzjb(
                    RawBytes.data(),
                    PhysicalBytes,
                    OutLogicalBytes.data(),
                    LogicalBytes))
                {
                    return false;
                }
            }
            else
            {
                return false;
            }

            if (HasCacheKey)
            {
                if (this->m_BlockCache.size() >= g_MaximumMetadataCacheEntries)
                {
                    this->m_BlockCache.clear();
                }
                this->m_BlockCache.emplace(CacheKey, OutLogicalBytes);
            }

            return true;
        }

        static std::uint32_t GetDnodeDataBlockSize(
            ParsedDnode const& Dnode)
        {
            std::uint16_t Sectors = Zfs::ReadUInt16(
                &Dnode.Raw.DataBlockSizeSectors,
                Dnode.IsBigEndian);
            return static_cast<std::uint32_t>(Sectors) * ZFS_SECTOR_SIZE;
        }

        static std::uint16_t GetDnodeBonusLength(
            ParsedDnode const& Dnode)
        {
            return Zfs::ReadUInt16(&Dnode.Raw.BonusLength, Dnode.IsBigEndian);
        }

        static const std::uint8_t* GetDnodeBonusPointer(
            ParsedDnode const& Dnode)
        {
            if (Dnode.Raw.BlockPointerCount < ZFS_DNODE_MIN_BLKPTR ||
                Dnode.Raw.BlockPointerCount > ZFS_DNODE_MAX_BLKPTR)
            {
                return nullptr;
            }
            std::size_t Offset =
                static_cast<std::size_t>(Dnode.Raw.BlockPointerCount) *
                sizeof(ZFS_BLOCK_POINTER);
            std::uint16_t BonusLen = Zfs::GetDnodeBonusLength(Dnode);
            if (Offset + BonusLen > sizeof(Dnode.Raw.Payload))
            {
                return nullptr;
            }
            return Dnode.Raw.Payload + Offset;
        }

        bool ReadDnodeDataBlock(
            ParsedDnode const& Dnode,
            std::uint64_t BlockId,
            bool CacheableMetadata,
            std::vector<std::uint8_t>& OutDataBlock,
            PMO_BOOL OutDataIsBigEndian)
        {
            std::uint32_t DataBlockSize = Zfs::GetDnodeDataBlockSize(Dnode);
            if (0 == DataBlockSize || DataBlockSize > ZFS_MAXIMUM_BLOCK_SIZE)
            {
                return false;
            }

            if (OutDataIsBigEndian)
            {
                *OutDataIsBigEndian = Dnode.IsBigEndian ? MO_TRUE : MO_FALSE;
            }

            std::uint64_t MaxBlockId = Zfs::ReadUInt64(
                &Dnode.Raw.MaxBlockId,
                Dnode.IsBigEndian);
            if (0 == Dnode.Raw.Levels ||
                0 == Dnode.Raw.BlockPointerCount ||
                Dnode.Raw.BlockPointerCount > ZFS_DNODE_MAX_BLKPTR ||
                Dnode.Raw.Levels > ZFS_DNODE_MAX_LEVELS)
            {
                return false;
            }

            if (BlockId > MaxBlockId)
            {
                OutDataBlock.assign(DataBlockSize, 0);
                return true;
            }

            std::uint64_t SubIndices[ZFS_DNODE_MAX_LEVELS] = {};
            std::uint64_t TopIndex = BlockId;

            if (Dnode.Raw.Levels > 1U)
            {
                if (Dnode.Raw.IndirectBlockShift < 9U ||
                    Dnode.Raw.IndirectBlockShift > 17U)
                {
                    return false;
                }

                std::uint64_t EntriesPerIndirect =
                    (1ULL << Dnode.Raw.IndirectBlockShift) /
                    sizeof(ZFS_BLOCK_POINTER);
                for (std::uint8_t Level = 1; Level < Dnode.Raw.Levels; ++Level)
                {
                    SubIndices[Level - 1U] = TopIndex % EntriesPerIndirect;
                    TopIndex /= EntriesPerIndirect;
                }
            }

            if (TopIndex >= Dnode.Raw.BlockPointerCount)
            {
                OutDataBlock.assign(DataBlockSize, 0);
                return true;
            }

            ZFS_BLOCK_POINTER CurrentRawBp = {};
            std::memcpy(
                &CurrentRawBp,
                Dnode.Raw.Payload + (TopIndex * sizeof(ZFS_BLOCK_POINTER)),
                sizeof(CurrentRawBp));
            ParsedBlockPointer CurrentBp =
                Zfs::DecodeBlockPointer(CurrentRawBp, Dnode.IsBigEndian);

            for (std::uint8_t Level = Dnode.Raw.Levels; Level > 1U; --Level)
            {
                if (Zfs::IsHoleBlockPointer(CurrentBp))
                {
                    OutDataBlock.assign(DataBlockSize, 0);
                    return true;
                }

                std::vector<std::uint8_t> IndirectBytes;
                MO_BOOL IndirectIsBigEndian = MO_FALSE;
                if (!this->ReadBlockFromPointer(
                    CurrentBp,
                    true,
                    IndirectBytes,
                    &IndirectIsBigEndian))
                {
                    return false;
                }

                std::uint64_t ChildIndex = SubIndices[Level - 2U];
                MO_UINT64 ChildByteOffset = 0;
                if (!::MoMileFixedIntegerCheckedMultiplication64(
                    &ChildByteOffset,
                    MO_FALSE,
                    ChildIndex,
                    sizeof(ZFS_BLOCK_POINTER)) ||
                    ChildByteOffset + sizeof(ZFS_BLOCK_POINTER) >
                        IndirectBytes.size())
                {
                    return false;
                }

                std::memcpy(
                    &CurrentRawBp,
                    IndirectBytes.data() + ChildByteOffset,
                    sizeof(CurrentRawBp));
                CurrentBp = Zfs::DecodeBlockPointer(
                    CurrentRawBp,
                    MO_FALSE != IndirectIsBigEndian);
            }

            if (Zfs::IsHoleBlockPointer(CurrentBp))
            {
                OutDataBlock.assign(DataBlockSize, 0);
                return true;
            }

            std::vector<std::uint8_t> LeafBytes;
            MO_BOOL LeafIsBigEndian = MO_FALSE;
            if (!this->ReadBlockFromPointer(
                CurrentBp,
                CacheableMetadata,
                LeafBytes,
                &LeafIsBigEndian))
            {
                return false;
            }

            if (OutDataIsBigEndian)
            {
                *OutDataIsBigEndian = LeafIsBigEndian;
            }

            if (LeafBytes.size() < DataBlockSize)
            {
                LeafBytes.resize(DataBlockSize, 0);
            }
            else if (LeafBytes.size() > DataBlockSize)
            {
                LeafBytes.resize(DataBlockSize);
            }
            OutDataBlock = std::move(LeafBytes);
            return true;
        }

        bool ReadObjectDnode(
            ParsedDnode const& MetaDnode,
            std::uint64_t ObjectId,
            ParsedDnode& OutObjectDnode)
        {
            if (0 == ObjectId)
            {
                return false;
            }

            std::uint32_t MetaBlockSize = Zfs::GetDnodeDataBlockSize(MetaDnode);
            if (0 == MetaBlockSize || 0 != (MetaBlockSize % ZFS_DNODE_SIZE))
            {
                return false;
            }

            std::uint64_t DnodesPerBlock = MetaBlockSize / ZFS_DNODE_SIZE;
            std::uint64_t BlockId = ObjectId / DnodesPerBlock;
            std::size_t OffsetInBlock = static_cast<std::size_t>(
                (ObjectId % DnodesPerBlock) * ZFS_DNODE_SIZE);

            std::vector<std::uint8_t> DnodeArrayBlock;
            MO_BOOL BlockIsBigEndian = MO_FALSE;
            if (!this->ReadDnodeDataBlock(
                MetaDnode,
                BlockId,
                true,
                DnodeArrayBlock,
                &BlockIsBigEndian))
            {
                return false;
            }

            if (OffsetInBlock + sizeof(ZFS_DNODE_PHYS) > DnodeArrayBlock.size())
            {
                return false;
            }

            OutObjectDnode.IsBigEndian = (MO_FALSE != BlockIsBigEndian);
            std::memcpy(
                &OutObjectDnode.Raw,
                DnodeArrayBlock.data() + OffsetInBlock,
                sizeof(ZFS_DNODE_PHYS));
            return ZFS_DMU_OT_NONE != OutObjectDnode.Raw.Type;
        }

        bool ReadObjectBytes(
            ParsedDnode const& Dnode,
            std::uint64_t ByteSize,
            bool CacheableMetadata,
            std::vector<std::uint8_t>& OutBytes)
        {
            if (ByteSize > (64ULL * 1024ULL * 1024ULL))
            {
                return false;
            }

            OutBytes.clear();
            if (0 == ByteSize)
            {
                return true;
            }

            std::uint32_t DataBlockSize = Zfs::GetDnodeDataBlockSize(Dnode);
            if (0 == DataBlockSize)
            {
                return false;
            }

            OutBytes.reserve(static_cast<std::size_t>(ByteSize));
            std::uint64_t BlockId = 0;
            while (OutBytes.size() < ByteSize)
            {
                std::vector<std::uint8_t> Block;
                if (!this->ReadDnodeDataBlock(
                    Dnode,
                    BlockId,
                    CacheableMetadata,
                    Block,
                    nullptr))
                {
                    return false;
                }

                std::size_t Need = static_cast<std::size_t>(
                    ByteSize - OutBytes.size());
                std::size_t CopyBytes = (std::min)(Need, Block.size());
                OutBytes.insert(
                    OutBytes.end(),
                    Block.begin(),
                    Block.begin() + CopyBytes);
                ++BlockId;
            }

            return true;
        }

        static bool ReadFatZapArrayChain(
            const std::uint8_t* ChunksBase,
            std::size_t NumChunks,
            std::uint16_t StartChunk,
            std::size_t ByteLength,
            bool LeafIsBigEndian,
            std::vector<std::uint8_t>& OutBytes)
        {
            OutBytes.clear();
            OutBytes.reserve(ByteLength);

            std::uint16_t CurrentChunk = StartChunk;
            std::uint32_t Steps = 0;
            while (OutBytes.size() < ByteLength)
            {
                if (ZFS_ZAP_LEAF_CHAIN_END == CurrentChunk ||
                    CurrentChunk >= NumChunks ||
                    ++Steps > g_MaximumZapChunksPerEntry)
                {
                    return false;
                }

                ZFS_ZAP_LEAF_ARRAY ArrayChunk = {};
                std::memcpy(
                    &ArrayChunk,
                    ChunksBase + (CurrentChunk * ZFS_ZAP_LEAF_CHUNK_SIZE),
                    sizeof(ArrayChunk));
                if (ZFS_ZAP_LEAF_CHUNK_ARRAY != ArrayChunk.Type)
                {
                    return false;
                }

                std::size_t Remaining = ByteLength - OutBytes.size();
                std::size_t CopyCount = (std::min)(
                    Remaining,
                    static_cast<std::size_t>(ZFS_ZAP_LEAF_ARRAY_BYTES));
                OutBytes.insert(
                    OutBytes.end(),
                    ArrayChunk.Array,
                    ArrayChunk.Array + CopyCount);

                CurrentChunk = Zfs::ReadUInt16(
                    &ArrayChunk.NextChunk,
                    LeafIsBigEndian);
            }

            return true;
        }

        bool EnumerateZapObject(
            ParsedDnode const& ZapDnode,
            std::vector<ZapAttribute>& OutAttributes)
        {
            OutAttributes.clear();
            std::uint32_t BlockSize = Zfs::GetDnodeDataBlockSize(ZapDnode);
            if (BlockSize < ZFS_SECTOR_SIZE ||
                BlockSize > ZFS_MAXIMUM_BLOCK_SIZE)
            {
                return false;
            }

            std::vector<std::uint8_t> Block0;
            MO_BOOL Block0IsBigEndian = MO_FALSE;
            if (!this->ReadDnodeDataBlock(
                ZapDnode,
                0,
                true,
                Block0,
                &Block0IsBigEndian))
            {
                return false;
            }

            bool IsBigEndian0 = (MO_FALSE != Block0IsBigEndian);
            std::uint64_t ZapBlockType =
                Zfs::ReadUInt64(Block0.data(), IsBigEndian0);

            if (ZFS_ZAP_BLOCK_TYPE_MICRO == ZapBlockType)
            {
                for (std::size_t Offset = sizeof(ZFS_MICRO_ZAP_HEADER);
                    Offset + sizeof(ZFS_MICRO_ZAP_ENTRY) <= Block0.size();
                    Offset += sizeof(ZFS_MICRO_ZAP_ENTRY))
                {
                    ZFS_MICRO_ZAP_ENTRY RawEntry = {};
                    std::memcpy(
                        &RawEntry,
                        Block0.data() + Offset,
                        sizeof(RawEntry));
                    if ('\0' == RawEntry.Name[0])
                    {
                        continue;
                    }

                    const void* NullPos = std::memchr(
                        RawEntry.Name,
                        '\0',
                        sizeof(RawEntry.Name));
                    if (!NullPos)
                    {
                        return false;
                    }

                    ZapAttribute Attr;
                    Attr.Name.assign(
                        RawEntry.Name,
                        static_cast<std::size_t>(
                            static_cast<const char*>(NullPos) - RawEntry.Name));
                    Attr.IntegerSize = 8;
                    Attr.Integers.push_back(
                        Zfs::ReadUInt64(&RawEntry.Value, IsBigEndian0));
                    OutAttributes.push_back(std::move(Attr));
                }
                return true;
            }

            if (ZFS_ZAP_BLOCK_TYPE_HEADER != ZapBlockType ||
                Block0.size() < sizeof(ZFS_FAT_ZAP_HEADER))
            {
                return false;
            }

            ZFS_FAT_ZAP_HEADER FatHeader = {};
            std::memcpy(&FatHeader, Block0.data(), sizeof(FatHeader));
            if (ZFS_FAT_ZAP_MAGIC !=
                Zfs::ReadUInt64(&FatHeader.Magic, IsBigEndian0))
            {
                return false;
            }

            std::uint64_t PtrTableBlock = Zfs::ReadUInt64(
                &FatHeader.PointerTable.Block,
                IsBigEndian0);
            std::uint64_t PtrTableNumBlocks = Zfs::ReadUInt64(
                &FatHeader.PointerTable.NumBlocks,
                IsBigEndian0);

            std::vector<std::uint64_t> CandidateLeafBlocks;
            if (0 == PtrTableBlock)
            {
                std::size_t TableOffset = Block0.size() / 2U;
                for (std::size_t Pos = TableOffset;
                    Pos + sizeof(MO_UINT64) <= Block0.size();
                    Pos += sizeof(MO_UINT64))
                {
                    std::uint64_t LeafBlk =
                        Zfs::ReadUInt64(Block0.data() + Pos, IsBigEndian0);
                    if (0 != LeafBlk)
                    {
                        CandidateLeafBlocks.push_back(LeafBlk);
                    }
                }
            }
            else
            {
                if (PtrTableNumBlocks > 4096U)
                {
                    return false;
                }
                for (std::uint64_t b = 0; b < PtrTableNumBlocks; ++b)
                {
                    std::vector<std::uint8_t> TableBlock;
                    MO_BOOL TableBigEndian = MO_FALSE;
                    if (!this->ReadDnodeDataBlock(
                        ZapDnode,
                        PtrTableBlock + b,
                        true,
                        TableBlock,
                        &TableBigEndian))
                    {
                        return false;
                    }
                    for (std::size_t Pos = 0;
                        Pos + sizeof(MO_UINT64) <= TableBlock.size();
                        Pos += sizeof(MO_UINT64))
                    {
                        std::uint64_t LeafBlk = Zfs::ReadUInt64(
                            TableBlock.data() + Pos,
                            MO_FALSE != TableBigEndian);
                        if (0 != LeafBlk)
                        {
                            CandidateLeafBlocks.push_back(LeafBlk);
                        }
                    }
                }
            }

            std::unordered_set<std::uint64_t> VisitedLeaves;
            for (std::uint64_t StartLeaf : CandidateLeafBlocks)
            {
                std::uint64_t CurrentLeaf = StartLeaf;
                while (0 != CurrentLeaf &&
                    VisitedLeaves.insert(CurrentLeaf).second)
                {
                    if (VisitedLeaves.size() > 65536U)
                    {
                        return false;
                    }

                    std::vector<std::uint8_t> LeafBytes;
                    MO_BOOL RawLeafBe = MO_FALSE;
                    if (!this->ReadDnodeDataBlock(
                        ZapDnode,
                        CurrentLeaf,
                        true,
                        LeafBytes,
                        &RawLeafBe))
                    {
                        return false;
                    }

                    bool LeafBe = (MO_FALSE != RawLeafBe);
                    std::size_t HashTableBytes = LeafBytes.size() / 16U;
                    if (LeafBytes.size() <
                        sizeof(ZFS_ZAP_LEAF_HEADER) + HashTableBytes)
                    {
                        return false;
                    }

                    ZFS_ZAP_LEAF_HEADER LeafHeader = {};
                    std::memcpy(
                        &LeafHeader,
                        LeafBytes.data(),
                        sizeof(LeafHeader));
                    if (ZFS_ZAP_BLOCK_TYPE_LEAF != Zfs::ReadUInt64(
                            &LeafHeader.BlockType,
                            LeafBe) ||
                        ZFS_ZAP_LEAF_MAGIC != Zfs::ReadUInt32(
                            &LeafHeader.Magic,
                            LeafBe))
                    {
                        return false;
                    }

                    std::size_t ChunksOffset =
                        sizeof(ZFS_ZAP_LEAF_HEADER) + HashTableBytes;
                    std::size_t NumChunks =
                        (LeafBytes.size() - ChunksOffset) /
                        ZFS_ZAP_LEAF_CHUNK_SIZE;
                    const std::uint8_t* ChunksBase =
                        LeafBytes.data() + ChunksOffset;
                    std::size_t HashEntries =
                        HashTableBytes / sizeof(MO_UINT16);

                    std::unordered_set<std::uint16_t> VisitedEntryChunks;
                    for (std::size_t h = 0; h < HashEntries; ++h)
                    {
                        std::uint16_t EntryIdx = Zfs::ReadUInt16(
                            LeafBytes.data() + sizeof(ZFS_ZAP_LEAF_HEADER) +
                                (h * sizeof(MO_UINT16)),
                            LeafBe);
                        while (ZFS_ZAP_LEAF_CHAIN_END != EntryIdx)
                        {
                            if (EntryIdx >= NumChunks ||
                                !VisitedEntryChunks.insert(EntryIdx).second)
                            {
                                return false;
                            }

                            ZFS_ZAP_LEAF_ENTRY Entry = {};
                            std::memcpy(
                                &Entry,
                                ChunksBase +
                                    (EntryIdx * ZFS_ZAP_LEAF_CHUNK_SIZE),
                                sizeof(Entry));
                            if (ZFS_ZAP_LEAF_CHUNK_ENTRY != Entry.Type)
                            {
                                return false;
                            }

                            std::uint16_t NameChunk =
                                Zfs::ReadUInt16(&Entry.NameChunk, LeafBe);
                            std::uint16_t NameLen =
                                Zfs::ReadUInt16(&Entry.NameLength, LeafBe);
                            std::uint16_t ValueChunk =
                                Zfs::ReadUInt16(&Entry.ValueChunk, LeafBe);
                            std::uint16_t ValueCount =
                                Zfs::ReadUInt16(&Entry.ValueLength, LeafBe);
                            if (0 == NameLen ||
                                NameLen > ZFS_ZAP_MAX_NAME_LENGTH ||
                                (1 != Entry.IntegerSize &&
                                 2 != Entry.IntegerSize &&
                                 4 != Entry.IntegerSize &&
                                 8 != Entry.IntegerSize))
                            {
                                return false;
                            }

                            std::vector<std::uint8_t> NameBytes;
                            std::size_t ValueByteLength =
                                static_cast<std::size_t>(ValueCount) *
                                Entry.IntegerSize;
                            std::vector<std::uint8_t> ValueBytes;
                            if (!Zfs::ReadFatZapArrayChain(
                                ChunksBase,
                                NumChunks,
                                NameChunk,
                                NameLen,
                                LeafBe,
                                NameBytes) ||
                                !Zfs::ReadFatZapArrayChain(
                                    ChunksBase,
                                    NumChunks,
                                    ValueChunk,
                                    ValueByteLength,
                                    LeafBe,
                                    ValueBytes))
                            {
                                return false;
                            }

                            while (!NameBytes.empty() && 0 == NameBytes.back())
                            {
                                NameBytes.pop_back();
                            }

                            ZapAttribute Attr;
                            Attr.Name.assign(
                                reinterpret_cast<const char*>(NameBytes.data()),
                                NameBytes.size());
                            Attr.IntegerSize = Entry.IntegerSize;
                            if (1 == Entry.IntegerSize)
                            {
                                Attr.RawBytes.assign(
                                    reinterpret_cast<const char*>(
                                        ValueBytes.data()),
                                    ValueBytes.size());
                                for (std::uint8_t Byte : ValueBytes)
                                {
                                    Attr.Integers.push_back(Byte);
                                }
                            }
                            else if (2 == Entry.IntegerSize)
                            {
                                for (std::size_t v = 0;
                                    v + 2 <= ValueBytes.size();
                                    v += 2)
                                {
                                    Attr.Integers.push_back(
                                        ::MoMileFixedIntegerReadBigEndian16(
                                            ValueBytes.data() + v));
                                }
                            }
                            else if (4 == Entry.IntegerSize)
                            {
                                for (std::size_t v = 0;
                                    v + 4 <= ValueBytes.size();
                                    v += 4)
                                {
                                    Attr.Integers.push_back(
                                        ::MoMileFixedIntegerReadBigEndian32(
                                            ValueBytes.data() + v));
                                }
                            }
                            else
                            {
                                for (std::size_t v = 0;
                                    v + 8 <= ValueBytes.size();
                                    v += 8)
                                {
                                    Attr.Integers.push_back(
                                        ::MoMileFixedIntegerReadBigEndian64(
                                            ValueBytes.data() + v));
                                }
                            }

                            OutAttributes.push_back(std::move(Attr));
                            EntryIdx = Zfs::ReadUInt16(
                                &Entry.NextEntryChunk,
                                LeafBe);
                        }
                    }

                    CurrentLeaf = Zfs::ReadUInt64(
                        &LeafHeader.NextLeafBlock,
                        LeafBe);
                }
            }

            return true;
        }

        static bool FindZapUInt64(
            std::vector<ZapAttribute> const& Attributes,
            const char* Name,
            PMO_UINT64 OutValue)
        {
            for (ZapAttribute const& Attr : Attributes)
            {
                if (Attr.Name == Name && !Attr.Integers.empty())
                {
                    *OutValue = Attr.Integers[0];
                    return true;
                }
            }
            return false;
        }

        bool ReadObjectSetFromBlockPointer(
            ParsedBlockPointer const& Bp,
            PMO_UINT64 OutObjectSetType,
            ParsedDnode& OutMetaDnode)
        {
            if (Zfs::IsHoleBlockPointer(Bp))
            {
                return false;
            }

            std::vector<std::uint8_t> ObjsetBytes;
            MO_BOOL ObjsetBigEndian = MO_FALSE;
            if (!this->ReadBlockFromPointer(
                Bp,
                true,
                ObjsetBytes,
                &ObjsetBigEndian) ||
                ObjsetBytes.size() < sizeof(ZFS_OBJSET_PHYS))
            {
                return false;
            }

            ZFS_OBJSET_PHYS RawObjset = {};
            std::memcpy(&RawObjset, ObjsetBytes.data(), sizeof(RawObjset));

            bool IsBe = (MO_FALSE != ObjsetBigEndian);
            *OutObjectSetType = Zfs::ReadUInt64(&RawObjset.ObjectSetType, IsBe);
            OutMetaDnode.IsBigEndian = IsBe;
            OutMetaDnode.Raw = RawObjset.MetaDnode;
            return ZFS_DMU_OT_DNODE == OutMetaDnode.Raw.Type;
        }

        void EnsureDirectoryItemChain(
            std::string const& RelativePath)
        {
            if (RelativePath.empty())
            {
                return;
            }

            std::size_t Pos = 0;
            while (Pos < RelativePath.size())
            {
                std::size_t NextSep = RelativePath.find('\\', Pos);
                std::string Prefix = (std::string::npos == NextSep)
                    ? RelativePath
                    : RelativePath.substr(0, NextSep);

                if (this->m_DirectoryPaths.insert(Prefix).second &&
                    this->m_Items.size() < g_MaximumItems)
                {
                    ZfsArchiveItem DirItem;
                    DirItem.Path = Prefix;
                    DirItem.IsDirectory = true;
                    DirItem.Mode = ZFS_MODE_DIRECTORY | 0755U;
                    this->m_Items.push_back(std::move(DirItem));
                }

                if (std::string::npos == NextSep)
                {
                    break;
                }
                Pos = NextSep + 1U;
            }
        }

        bool ReadSaTables(
            ParsedDnode const& MetaDnode,
            std::uint64_t SaObject,
            SaTables& Tables)
        {
            ParsedDnode Dnode;
            std::vector<ZapAttribute> Entries;
            auto ReadZap = [&](std::uint64_t Id)
            {
                return this->ReadObjectDnode(MetaDnode, Id, Dnode) &&
                    this->EnumerateZapObject(Dnode, Entries);
            };

            MO_UINT64 Registry = 0;
            MO_UINT64 Layouts = 0;
            if (!ReadZap(SaObject) ||
                !Zfs::FindZapUInt64(Entries, "REGISTRY", &Registry) ||
                !Zfs::FindZapUInt64(Entries, "LAYOUTS", &Layouts) ||
                !ReadZap(Registry))
            {
                return false;
            }

            for (ZapAttribute& Entry : Entries)
            {
                if (8 != Entry.IntegerSize || 1 != Entry.Integers.size())
                {
                    return false;
                }
                // Bits 0..15 identify the attribute. Bits 24..39 give its
                // fixed byte length, or zero for a length stored in the SA.
                std::uint64_t Value = Entry.Integers[0];
                SaTables::Attribute Attr =
                {
                    std::move(Entry.Name),
                    static_cast<std::uint16_t>(Value >> 24),
                };
                if (!Tables.Registry.emplace(
                    Value & 0xFFFFU,
                    std::move(Attr)).second)
                {
                    return false;
                }
            }
            if (!ReadZap(Layouts))
            {
                return false;
            }
            for (ZapAttribute& Entry : Entries)
            {
                if (2 != Entry.IntegerSize || !Tables.Layouts.emplace(
                    std::move(Entry.Name), std::move(Entry.Integers)).second)
                {
                    return false;
                }
            }
            return true;
        }

        static bool ReadZnode(
            ParsedDnode const& Dnode,
            SaTables const& Tables,
            ZFS_ZNODE_PHYS& Znode,
            const std::uint8_t*& InlineData,
            std::size_t& InlineSize)
        {
            const std::uint8_t* Bonus = Zfs::GetDnodeBonusPointer(Dnode);
            std::size_t Size = Zfs::GetDnodeBonusLength(Dnode);
            if (!Bonus)
            {
                return false;
            }
            if (g_SaBonusType != Dnode.Raw.BonusType)
            {
                if (Size < sizeof(Znode))
                {
                    return false;
                }
                std::memcpy(&Znode, Bonus, sizeof(Znode));
                InlineData = Bonus + sizeof(Znode);
                InlineSize = Size - sizeof(Znode);
                return true;
            }

            // Inline SA: low 10 bits select the layout, high bits give the
            // header length in 8-byte units. Variable lengths start at byte 6.
            bool Be = Dnode.IsBigEndian;
            if (Size < 8 || g_SaMagic != Zfs::ReadUInt32(Bonus, Be))
            {
                return false;
            }
            std::uint16_t Info = Zfs::ReadUInt16(Bonus + 4, Be);
            auto Layout = Tables.Layouts.find(std::to_string(Info & 0x3FFU));
            std::size_t HeaderSize = (Info >> 10) * 8U;
            if (Layout == Tables.Layouts.end() ||
                HeaderSize < 8 || HeaderSize > Size)
            {
                return false;
            }

            // Keep the original byte order for the existing znode reader.
            const struct
            {
                const char* Name;
                void* Data;
                std::size_t Size;
            } Fields[] =
            {
                { "ZPL_MODE", &Znode.Mode, sizeof(Znode.Mode) },
                { "ZPL_SIZE", &Znode.Size, sizeof(Znode.Size) },
                { "ZPL_LINKS", &Znode.Links, sizeof(Znode.Links) },
                { "ZPL_UID", &Znode.UserId, sizeof(Znode.UserId) },
                { "ZPL_GID", &Znode.GroupId, sizeof(Znode.GroupId) },
                { "ZPL_ATIME", Znode.AccessTime, sizeof(Znode.AccessTime) },
                { "ZPL_MTIME", Znode.ModifiedTime, sizeof(Znode.ModifiedTime) },
                { "ZPL_CTIME", Znode.ChangeTime, sizeof(Znode.ChangeTime) },
                { "ZPL_CRTIME", Znode.CreationTime, sizeof(Znode.CreationTime) },
            };
            bool HasSize = false;
            std::size_t Offset = HeaderSize;
            std::size_t LengthOffset = 6;
            for (std::uint64_t Id : Layout->second)
            {
                auto It = Tables.Registry.find(Id);
                if (It == Tables.Registry.end())
                {
                    return false;
                }
                SaTables::Attribute const& Attr = It->second;
                std::size_t Length = Attr.Size;
                if (0 == Length)
                {
                    if (LengthOffset + 2 > HeaderSize)
                    {
                        return false;
                    }
                    Length = Zfs::ReadUInt16(Bonus + LengthOffset, Be);
                    LengthOffset += 2;
                }
                if (Offset + Length > Size)
                {
                    return false;
                }
                if ("ZPL_SYMLINK" == Attr.Name)
                {
                    InlineData = Bonus + Offset;
                    InlineSize = Length;
                }
                for (auto const& Field : Fields)
                {
                    if (Attr.Name == Field.Name)
                    {
                        if (Length != Field.Size)
                        {
                            return false;
                        }
                        std::memcpy(Field.Data, Bonus + Offset, Length);
                        HasSize = HasSize || Field.Data == &Znode.Size;
                        break;
                    }
                }
                Offset = (Offset + Length + 7U) & ~static_cast<std::size_t>(7U);
            }
            return HasSize && 0 != Znode.Mode;
        }

        bool TraverseZplDirectory(
            ParsedDnode const& FsMetaDnode,
            SaTables const& Tables,
            std::uint64_t DirectoryObjectId,
            std::string const& CurrentPrefix,
            std::uint32_t Depth,
            std::unordered_set<std::uint64_t>& VisitedDirectories)
        {
            if (Depth > g_MaximumDirectoryDepth)
            {
                return false;
            }

            ParsedDnode DirDnode;
            if (!this->ReadObjectDnode(
                FsMetaDnode,
                DirectoryObjectId,
                DirDnode))
            {
                return false;
            }

            std::vector<ZapAttribute> Entries;
            if (!this->EnumerateZapObject(DirDnode, Entries))
            {
                return false;
            }

            std::sort(
                Entries.begin(),
                Entries.end(),
                [](ZapAttribute const& Left, ZapAttribute const& Right)
                {
                    return Left.Name < Right.Name;
                });

            for (ZapAttribute const& Entry : Entries)
            {
                if (!IsValidUtf8Component(Entry.Name) || Entry.Integers.empty())
                {
                    continue;
                }

                std::uint64_t ChildObjId =
                    Entry.Integers[0] & ZFS_DIRECTORY_ENTRY_OBJECT_MASK;
                if (0 == ChildObjId)
                {
                    continue;
                }

                ParsedDnode ChildDnode;
                if (!this->ReadObjectDnode(FsMetaDnode, ChildObjId, ChildDnode))
                {
                    continue;
                }

                ZFS_ZNODE_PHYS RawZnode = {};
                const std::uint8_t* InlineData = nullptr;
                std::size_t InlineSize = 0;
                if (!Zfs::ReadZnode(
                    ChildDnode, Tables, RawZnode, InlineData, InlineSize))
                {
                    continue;
                }
                bool ZnodeBe = ChildDnode.IsBigEndian;

                std::uint64_t Mode64 = Zfs::ReadUInt64(&RawZnode.Mode, ZnodeBe);
                std::uint32_t FileType =
                    static_cast<std::uint32_t>(Mode64) & ZFS_MODE_TYPE_MASK;
                std::uint64_t FileSize =
                    Zfs::ReadUInt64(&RawZnode.Size, ZnodeBe);

                std::string ChildPath = CurrentPrefix.empty()
                    ? Entry.Name
                    : (CurrentPrefix + "\\" + Entry.Name);

                ZfsArchiveItem Item;
                Item.Path = ChildPath;
                Item.Inode = ChildObjId;
                Item.Links = Zfs::ReadUInt64(&RawZnode.Links, ZnodeBe);
                Item.Mode = static_cast<std::uint32_t>(Mode64);
                Item.UserId = static_cast<std::uint32_t>(
                    Zfs::ReadUInt64(&RawZnode.UserId, ZnodeBe));
                Item.GroupId = static_cast<std::uint32_t>(
                    Zfs::ReadUInt64(&RawZnode.GroupId, ZnodeBe));

                Item.HasAccessTime = TryConvertUnixTimeToFileTime(
                    Zfs::ReadUInt64(&RawZnode.AccessTime[0], ZnodeBe),
                    Zfs::ReadUInt64(&RawZnode.AccessTime[1], ZnodeBe),
                    &Item.AccessTime);
                Item.HasModifiedTime = TryConvertUnixTimeToFileTime(
                    Zfs::ReadUInt64(&RawZnode.ModifiedTime[0], ZnodeBe),
                    Zfs::ReadUInt64(&RawZnode.ModifiedTime[1], ZnodeBe),
                    &Item.ModifiedTime);
                Item.HasChangeTime = TryConvertUnixTimeToFileTime(
                    Zfs::ReadUInt64(&RawZnode.ChangeTime[0], ZnodeBe),
                    Zfs::ReadUInt64(&RawZnode.ChangeTime[1], ZnodeBe),
                    &Item.ChangeTime);
                Item.HasCreationTime = TryConvertUnixTimeToFileTime(
                    Zfs::ReadUInt64(&RawZnode.CreationTime[0], ZnodeBe),
                    Zfs::ReadUInt64(&RawZnode.CreationTime[1], ZnodeBe),
                    &Item.CreationTime);

                // With bit 0 set in the dnode flags byte, usage is already
                // measured in bytes rather than 512-byte sectors.
                MO_UINT64 PackBytes = 0;
                if (::MoMileFixedIntegerCheckedMultiplication64(
                    &PackBytes,
                    MO_FALSE,
                    Zfs::ReadUInt64(&ChildDnode.Raw.AllocatedSectors, ZnodeBe),
                    (ChildDnode.Raw.Padding1[0] & 1U) ? 1U : ZFS_SECTOR_SIZE))
                {
                    Item.PackSize = PackBytes;
                }

                if (ZFS_MODE_DIRECTORY == FileType)
                {
                    if (!VisitedDirectories.insert(ChildObjId).second)
                    {
                        continue;
                    }

                    Item.IsDirectory = true;
                    Item.Size = 0;
                    Item.PackSize = 0;

                    if (this->m_DirectoryPaths.insert(ChildPath).second)
                    {
                        if (this->m_Items.size() >= g_MaximumItems)
                        {
                            return false;
                        }
                        this->m_Items.push_back(std::move(Item));
                    }

                    if (!this->TraverseZplDirectory(
                        FsMetaDnode,
                        Tables,
                        ChildObjId,
                        ChildPath,
                        Depth + 1U,
                        VisitedDirectories))
                    {
                        return false;
                    }
                }
                else if (ZFS_MODE_SYMBOLIC_LINK == FileType)
                {
                    if (FileSize > 65536U)
                    {
                        continue;
                    }

                    Item.IsSymbolicLink = true;
                    Item.Size = FileSize;

                    ZFS_BLOCK_POINTER FirstRawBp = {};
                    std::memcpy(
                        &FirstRawBp,
                        ChildDnode.Raw.Payload,
                        sizeof(FirstRawBp));
                    ParsedBlockPointer FirstBp =
                        Zfs::DecodeBlockPointer(FirstRawBp, ZnodeBe);

                    if (!Zfs::IsHoleBlockPointer(FirstBp))
                    {
                        std::vector<std::uint8_t> LinkBytes;
                        if (this->ReadObjectBytes(
                            ChildDnode,
                            FileSize,
                            true,
                            LinkBytes))
                        {
                            Item.SymbolicLinkTarget.assign(
                                reinterpret_cast<const char*>(LinkBytes.data()),
                                LinkBytes.size());
                        }
                        Item.HasDataDnode = true;
                        Item.DataDnode = ChildDnode;
                    }
                    else if (InlineData && FileSize <= InlineSize)
                    {
                        Item.SymbolicLinkTarget.assign(
                            reinterpret_cast<const char*>(InlineData),
                            static_cast<std::size_t>(FileSize));
                    }

                    if (this->m_Items.size() >= g_MaximumItems)
                    {
                        return false;
                    }
                    this->m_Items.push_back(std::move(Item));
                }
                else if (ZFS_MODE_REGULAR_FILE == FileType)
                {
                    Item.Size = FileSize;
                    Item.HasDataDnode = true;
                    Item.DataDnode = ChildDnode;

                    if (this->m_Items.size() >= g_MaximumItems)
                    {
                        return false;
                    }
                    this->m_Items.push_back(std::move(Item));
                }
            }

            return true;
        }

        bool TraverseZfsObjectSet(
            ParsedBlockPointer const& DatasetBp,
            std::string const& MountPrefix)
        {
            if (Zfs::IsHoleBlockPointer(DatasetBp))
            {
                return true;
            }

            MO_UINT64 ObjsetType = 0;
            ParsedDnode ObjsetMetaDnode;
            if (!this->ReadObjectSetFromBlockPointer(
                DatasetBp,
                &ObjsetType,
                ObjsetMetaDnode))
            {
                return false;
            }

            if (ZFS_DMU_OST_ZFS == ObjsetType)
            {
                this->EnsureDirectoryItemChain(MountPrefix);

                ParsedDnode MasterNode;
                std::vector<ZapAttribute> MasterAttrs;
                MO_UINT64 RootDirObj = 0;
                if (!this->ReadObjectDnode(
                    ObjsetMetaDnode,
                    ZFS_ZPL_MASTER_NODE_OBJECT_ID,
                    MasterNode) ||
                    !this->EnumerateZapObject(MasterNode, MasterAttrs) ||
                    !Zfs::FindZapUInt64(
                        MasterAttrs,
                        ZFS_ZPL_ROOT_KEY,
                        &RootDirObj) ||
                    0 == RootDirObj)
                {
                    return false;
                }

                SaTables Tables;
                MO_UINT64 SaObject = 0;
                if (Zfs::FindZapUInt64(
                    MasterAttrs, ZFS_ZPL_SA_ATTRS_KEY, &SaObject) &&
                    0 != SaObject &&
                    !this->ReadSaTables(ObjsetMetaDnode, SaObject, Tables))
                {
                    return false;
                }

                std::unordered_set<std::uint64_t> VisitedDirs;
                VisitedDirs.insert(RootDirObj);
                return this->TraverseZplDirectory(
                    ObjsetMetaDnode,
                    Tables,
                    RootDirObj,
                    MountPrefix,
                    0,
                    VisitedDirs);
            }

            if (ZFS_DMU_OST_ZVOL == ObjsetType && !MountPrefix.empty())
            {
                std::size_t LastSlash = MountPrefix.rfind('\\');
                if (std::string::npos != LastSlash)
                {
                    this->EnsureDirectoryItemChain(
                        MountPrefix.substr(0, LastSlash));
                }

                ParsedDnode VolDataDnode;
                ParsedDnode VolPropsDnode;
                std::vector<ZapAttribute> VolProps;
                MO_UINT64 VolSize = 0;
                if (!this->ReadObjectDnode(
                    ObjsetMetaDnode,
                    ZFS_ZVOL_DATA_OBJECT_ID,
                    VolDataDnode) ||
                    !this->ReadObjectDnode(
                        ObjsetMetaDnode,
                        ZFS_ZVOL_PROPERTIES_OBJECT_ID,
                        VolPropsDnode) ||
                    !this->EnumerateZapObject(VolPropsDnode, VolProps) ||
                    !Zfs::FindZapUInt64(VolProps, ZFS_ZVOL_SIZE_KEY, &VolSize))
                {
                    return false;
                }

                ZfsArchiveItem VolItem;
                VolItem.Path = MountPrefix;
                VolItem.IsDirectory = false;
                VolItem.HasDataDnode = true;
                VolItem.DataDnode = VolDataDnode;
                VolItem.Size = VolSize;
                VolItem.Inode = ZFS_ZVOL_DATA_OBJECT_ID;
                VolItem.Mode = ZFS_MODE_REGULAR_FILE | 0644U;
                MO_UINT64 PackBytes = 0;
                if (::MoMileFixedIntegerCheckedMultiplication64(
                    &PackBytes,
                    MO_FALSE,
                    Zfs::ReadUInt64(
                        &VolDataDnode.Raw.AllocatedSectors,
                        VolDataDnode.IsBigEndian),
                    ZFS_SECTOR_SIZE))
                {
                    VolItem.PackSize = PackBytes;
                }

                if (this->m_Items.size() >= g_MaximumItems)
                {
                    return false;
                }
                this->m_Items.push_back(std::move(VolItem));
            }

            return true;
        }

        bool TraverseDslDirectory(
            ParsedDnode const& MosMetaDnode,
            std::uint64_t DslDirObjectId,
            std::string const& DatasetPrefix,
            std::uint32_t Depth,
            std::unordered_set<std::uint64_t>& VisitedDslDirs)
        {
            if (Depth > g_MaximumDatasetDepth ||
                !VisitedDslDirs.insert(DslDirObjectId).second)
            {
                return false;
            }

            ParsedDnode DslDirDnode;
            if (!this->ReadObjectDnode(
                MosMetaDnode,
                DslDirObjectId,
                DslDirDnode))
            {
                return false;
            }

            const std::uint8_t* DirBonus =
                Zfs::GetDnodeBonusPointer(DslDirDnode);
            std::uint16_t DirBonusLen = Zfs::GetDnodeBonusLength(DslDirDnode);
            if (!DirBonus || DirBonusLen < sizeof(ZFS_DSL_DIR_PHYS))
            {
                return false;
            }

            ZFS_DSL_DIR_PHYS RawDir = {};
            std::memcpy(&RawDir, DirBonus, sizeof(RawDir));
            bool DirBe = DslDirDnode.IsBigEndian;

            if (0 == Depth)
            {
                std::uint64_t UsedBytes =
                    Zfs::ReadUInt64(&RawDir.UsedBytes, DirBe);
                if (this->m_AllocatableSize >= UsedBytes)
                {
                    this->m_FreeSpace = this->m_AllocatableSize - UsedBytes;
                    this->m_HasFreeSpace = true;
                }
            }

            std::uint64_t HeadDatasetId =
                Zfs::ReadUInt64(&RawDir.HeadDatasetObject, DirBe);
            if (0 != HeadDatasetId)
            {
                ParsedDnode DatasetDnode;
                if (!this->ReadObjectDnode(
                    MosMetaDnode,
                    HeadDatasetId,
                    DatasetDnode))
                {
                    return false;
                }

                const std::uint8_t* DsBonus =
                    Zfs::GetDnodeBonusPointer(DatasetDnode);
                std::uint16_t DsBonusLen =
                    Zfs::GetDnodeBonusLength(DatasetDnode);
                if (!DsBonus || DsBonusLen < sizeof(ZFS_DSL_DATASET_PHYS))
                {
                    return false;
                }

                ZFS_DSL_DATASET_PHYS RawDs = {};
                std::memcpy(&RawDs, DsBonus, sizeof(RawDs));
                bool DsBe = DatasetDnode.IsBigEndian;

                ParsedBlockPointer ActiveBp =
                    Zfs::DecodeBlockPointer(RawDs.BlockPointer, DsBe);
                if (!this->TraverseZfsObjectSet(ActiveBp, DatasetPrefix))
                {
                    return false;
                }

                std::uint64_t SnapMapId =
                    Zfs::ReadUInt64(&RawDs.SnapshotNamesZapObject, DsBe);
                if (0 != SnapMapId)
                {
                    ParsedDnode SnapZapDnode;
                    std::vector<ZapAttribute> SnapEntries;
                    if (this->ReadObjectDnode(
                        MosMetaDnode,
                        SnapMapId,
                        SnapZapDnode) &&
                        this->EnumerateZapObject(SnapZapDnode, SnapEntries))
                    {
                        std::sort(
                            SnapEntries.begin(),
                            SnapEntries.end(),
                            [](ZapAttribute const& L, ZapAttribute const& R)
                            {
                                return L.Name < R.Name;
                            });

                        for (ZapAttribute const& Snap : SnapEntries)
                        {
                            if (!IsValidUtf8Component(Snap.Name) ||
                                Snap.Integers.empty() ||
                                0 == Snap.Integers[0])
                            {
                                continue;
                            }

                            ParsedDnode SnapDsDnode;
                            if (!this->ReadObjectDnode(
                                MosMetaDnode,
                                Snap.Integers[0],
                                SnapDsDnode))
                            {
                                continue;
                            }

                            const std::uint8_t* SnapBonus =
                                Zfs::GetDnodeBonusPointer(SnapDsDnode);
                            if (!SnapBonus ||
                                Zfs::GetDnodeBonusLength(SnapDsDnode) <
                                    sizeof(ZFS_DSL_DATASET_PHYS))
                            {
                                continue;
                            }

                            ZFS_DSL_DATASET_PHYS RawSnapDs = {};
                            std::memcpy(
                                &RawSnapDs,
                                SnapBonus,
                                sizeof(RawSnapDs));
                            ParsedBlockPointer SnapBp = Zfs::DecodeBlockPointer(
                                RawSnapDs.BlockPointer,
                                SnapDsDnode.IsBigEndian);

                            std::string SnapPrefix = DatasetPrefix.empty()
                                ? (".zfs\\snapshot\\" + Snap.Name)
                                : (DatasetPrefix + "\\.zfs\\snapshot\\" +
                                    Snap.Name);
                            this->TraverseZfsObjectSet(SnapBp, SnapPrefix);
                        }
                    }
                }
            }

            std::uint64_t ChildMapId =
                Zfs::ReadUInt64(&RawDir.ChildDirectoryZapObject, DirBe);
            if (0 != ChildMapId)
            {
                ParsedDnode ChildZapDnode;
                std::vector<ZapAttribute> ChildDirs;
                if (!this->ReadObjectDnode(
                    MosMetaDnode,
                    ChildMapId,
                    ChildZapDnode) ||
                    !this->EnumerateZapObject(ChildZapDnode, ChildDirs))
                {
                    return false;
                }

                std::sort(
                    ChildDirs.begin(),
                    ChildDirs.end(),
                    [](ZapAttribute const& L, ZapAttribute const& R)
                    {
                        return L.Name < R.Name;
                    });

                for (ZapAttribute const& Child : ChildDirs)
                {
                    if (Child.Name.empty() ||
                        '$' == Child.Name[0] ||
                        !IsValidUtf8Component(Child.Name) ||
                        Child.Integers.empty() ||
                        0 == Child.Integers[0])
                    {
                        continue;
                    }

                    std::string ChildPrefix = DatasetPrefix.empty()
                        ? Child.Name
                        : (DatasetPrefix + "\\" + Child.Name);
                    if (!this->TraverseDslDirectory(
                        MosMetaDnode,
                        Child.Integers[0],
                        ChildPrefix,
                        Depth + 1U,
                        VisitedDslDirs))
                    {
                        return false;
                    }
                }
            }

            return true;
        }

        bool FindActiveUberblock(
            std::uint64_t BundleSize,
            LabelConfigInfo& OutLabelConfig,
            ZFS_UBERBLOCK& OutUberblock,
            PMO_BOOL OutUbIsBigEndian)
        {
            if (BundleSize < ZFS_VDEV_DATA_OFFSET + ZFS_SECTOR_SIZE)
            {
                return false;
            }

            std::uint64_t AlignedSize = BundleSize &
                ~static_cast<std::uint64_t>(ZFS_VDEV_LABEL_SIZE - 1U);
            std::uint64_t LabelOffsets[ZFS_VDEV_LABEL_COUNT] =
            {
                0ULL,
                ZFS_VDEV_LABEL_SIZE,
                0ULL,
                0ULL,
            };
            std::size_t LabelCount = 2;
            if (AlignedSize >= ZFS_VDEV_DATA_OFFSET + ZFS_VDEV_END_LABELS_SIZE)
            {
                LabelOffsets[2] = AlignedSize - ZFS_VDEV_END_LABELS_SIZE;
                LabelOffsets[3] = AlignedSize - ZFS_VDEV_LABEL_SIZE;
                LabelCount = 4;
            }

            bool FoundAnyUberblock = false;
            std::uint64_t BestTxg = 0;
            std::uint64_t BestTimestamp = 0;
            bool BestIsBigEndian = false;

            std::vector<std::uint8_t> NvlistBytes(ZFS_VDEV_LABEL_NVLIST_SIZE);
            std::vector<std::uint8_t> UbRingBytes(
                ZFS_VDEV_LABEL_UBERBLOCK_ARRAY_SIZE);

            for (std::size_t l = 0; l < LabelCount; ++l)
            {
                std::uint64_t LabelBase = LabelOffsets[l];
                std::uint64_t NvOffset =
                    LabelBase +
                    ZFS_VDEV_LABEL_BLANK_SIZE +
                    ZFS_VDEV_LABEL_BOOT_HEADER_SIZE;
                std::uint64_t UbArrayOffset =
                    NvOffset + ZFS_VDEV_LABEL_NVLIST_SIZE;

                LabelConfigInfo CurrentConfig;
                if (S_OK == this->ReadFileStream(
                    NvOffset,
                    NvlistBytes.data(),
                    NvlistBytes.size()))
                {
                    Zfs::ParsePackedNvlistBuffer(
                        NvlistBytes.data(),
                        NvlistBytes.size() - sizeof(ZFS_ZIO_BLOCK_TAIL),
                        CurrentConfig);
                }

                if (CurrentConfig.Valid &&
                    (ZFS_POOL_STATE_DESTROYED == CurrentConfig.PoolState ||
                     "raidz" == CurrentConfig.TopVdevType))
                {
                    continue;
                }

                if (S_OK != this->ReadFileStream(
                    UbArrayOffset,
                    UbRingBytes.data(),
                    UbRingBytes.size()))
                {
                    continue;
                }

                std::uint32_t CandidateShifts[4] = { 10U, 11U, 12U, 13U };
                std::size_t ShiftCount = 4;
                if (CurrentConfig.Valid && CurrentConfig.Ashift >= 9U &&
                    CurrentConfig.Ashift <= 13U)
                {
                    CandidateShifts[0] = (std::max)(
                        static_cast<std::uint32_t>(ZFS_UBERBLOCK_MINIMUM_SHIFT),
                        static_cast<std::uint32_t>(CurrentConfig.Ashift));
                    ShiftCount = 1;
                }

                for (std::size_t s = 0; s < ShiftCount; ++s)
                {
                    std::size_t SlotSize = static_cast<std::size_t>(1U)
                        << CandidateShifts[s];
                    for (std::size_t Off = 0;
                        Off + SlotSize <= UbRingBytes.size();
                        Off += SlotSize)
                    {
                        const std::uint8_t* SlotPtr = UbRingBytes.data() + Off;
                        bool UbBe = false;
                        if (ZFS_UBERBLOCK_MAGIC ==
                            ::MoMileFixedIntegerReadLittleEndian64(SlotPtr))
                        {
                            UbBe = false;
                        }
                        else if (ZFS_UBERBLOCK_MAGIC ==
                            ::MoMileFixedIntegerReadBigEndian64(SlotPtr))
                        {
                            UbBe = true;
                        }
                        else
                        {
                            continue;
                        }

                        ZFS_UBERBLOCK RawUb = {};
                        std::memcpy(&RawUb, SlotPtr, sizeof(RawUb));
                        std::uint64_t UbVersion =
                            Zfs::ReadUInt64(&RawUb.Version, UbBe);
                        std::uint64_t UbTxg =
                            Zfs::ReadUInt64(&RawUb.TransactionGroup, UbBe);
                        std::uint64_t UbTime =
                            Zfs::ReadUInt64(&RawUb.Timestamp, UbBe);

                        if (0 == UbVersion || 0 == UbTxg)
                        {
                            continue;
                        }
                        if (CurrentConfig.Valid &&
                            UbTxg < CurrentConfig.LabelTransactionGroup)
                        {
                            continue;
                        }

                        MO_BOOL TailBe = MO_FALSE;
                        if (!Zfs::VerifySelfChecksummingSha256Block(
                            SlotPtr,
                            SlotSize,
                            UbArrayOffset + Off,
                            UbArrayOffset + Off,
                            &TailBe) ||
                            (MO_FALSE != TailBe) != UbBe)
                        {
                            continue;
                        }

                        if (!FoundAnyUberblock ||
                            UbTxg > BestTxg ||
                            (UbTxg == BestTxg && UbTime > BestTimestamp))
                        {
                            FoundAnyUberblock = true;
                            BestTxg = UbTxg;
                            BestTimestamp = UbTime;
                            BestIsBigEndian = UbBe;
                            OutUberblock = RawUb;
                            if (CurrentConfig.Valid)
                            {
                                OutLabelConfig = CurrentConfig;
                            }
                        }
                    }
                }
            }

            if (FoundAnyUberblock && OutUbIsBigEndian)
            {
                *OutUbIsBigEndian = BestIsBigEndian ? MO_TRUE : MO_FALSE;
            }
            return FoundAnyUberblock;
        }

        HRESULT ExtractItemData(
            ZfsArchiveItem const& Item,
            ISequentialOutStream* OutputStream,
            PINT32 OutOperationResult)
        {
            *OutOperationResult = SevenZipExtractOperationResultSuccess;
            if (Item.IsDirectory || 0 == Item.Size)
            {
                return S_OK;
            }

            if (!Item.HasDataDnode)
            {
                if (Item.IsSymbolicLink &&
                    Item.SymbolicLinkTarget.size() == Item.Size)
                {
                    if (OutputStream)
                    {
                        HRESULT hr = Zfs::WriteSequentialStream(
                            OutputStream,
                            Item.SymbolicLinkTarget.data(),
                            Item.SymbolicLinkTarget.size());
                        if (FAILED(hr))
                        {
                            return hr;
                        }
                    }
                    return S_OK;
                }

                *OutOperationResult = SevenZipExtractOperationResultDataError;
                return S_OK;
            }

            std::uint32_t DataBlockSize =
                Zfs::GetDnodeDataBlockSize(Item.DataDnode);
            if (0 == DataBlockSize)
            {
                *OutOperationResult = SevenZipExtractOperationResultDataError;
                return S_OK;
            }

            std::uint64_t Written = 0;
            std::uint64_t BlockId = 0;
            while (Written < Item.Size)
            {
                std::vector<std::uint8_t> BlockBytes;
                if (!this->ReadDnodeDataBlock(
                    Item.DataDnode,
                    BlockId,
                    false,
                    BlockBytes,
                    nullptr))
                {
                    *OutOperationResult =
                        SevenZipExtractOperationResultDataError;
                    return S_OK;
                }

                std::size_t ChunkSize = static_cast<std::size_t>(
                    (std::min)(
                        Item.Size - Written,
                        static_cast<std::uint64_t>(BlockBytes.size())));
                if (OutputStream && ChunkSize > 0)
                {
                    HRESULT hr = Zfs::WriteSequentialStream(
                        OutputStream,
                        BlockBytes.data(),
                        ChunkSize);
                    if (FAILED(hr))
                    {
                        return hr;
                    }
                }

                Written += ChunkSize;
                ++BlockId;
            }

            return S_OK;
        }

    public:

        Zfs()
        {
        }

        virtual ~Zfs()
        {
            this->Close();
        }

        HRESULT STDMETHODCALLTYPE Open(
            _In_ IInStream* Stream,
            _In_opt_ const PUINT64 MaxCheckStartPosition,
            _In_opt_ IArchiveOpenCallback* OpenCallback)
        {
            UNREFERENCED_PARAMETER(MaxCheckStartPosition);
            UNREFERENCED_PARAMETER(OpenCallback);

            if (!Stream)
            {
                return E_INVALIDARG;
            }

            this->Close();

            UINT64 BundleSize = 0;
            HRESULT hr = Stream->Seek(0, STREAM_SEEK_END, &BundleSize);
            if (FAILED(hr))
            {
                return hr;
            }

            this->m_FileStream = Stream;
            this->m_FileStream->AddRef();

            LabelConfigInfo LabelConfig;
            ZFS_UBERBLOCK ActiveUb = {};
            MO_BOOL UbIsBigEndian = MO_FALSE;
            if (!this->FindActiveUberblock(
                BundleSize,
                LabelConfig,
                ActiveUb,
                &UbIsBigEndian))
            {
                this->Close();
                return S_FALSE;
            }

            bool UbBe = (MO_FALSE != UbIsBigEndian);
            this->m_PoolVersion = Zfs::ReadUInt64(&ActiveUb.Version, UbBe);
            this->m_HasModifiedTime = TryConvertUnixTimeToFileTime(
                Zfs::ReadUInt64(&ActiveUb.Timestamp, UbBe),
                0,
                &this->m_ModifiedTime);

            if (LabelConfig.Valid)
            {
                this->m_VolumeName = LabelConfig.PoolName;
                this->m_LocalTopVdevId =
                    static_cast<std::uint32_t>(LabelConfig.TopVdevId);
                this->m_AllocatableSize = LabelConfig.AllocatableSize;
            }

            this->m_PhysicalSize = BundleSize;
            if (this->m_AllocatableSize > 0)
            {
                MO_UINT64 ComputedPhysical = 0;
                if (::MoMileFixedIntegerCheckedAddition64(
                    &ComputedPhysical,
                    MO_FALSE,
                    this->m_AllocatableSize,
                    ZFS_VDEV_DATA_OFFSET + ZFS_VDEV_END_LABELS_SIZE) &&
                    ComputedPhysical <= BundleSize)
                {
                    this->m_PhysicalSize = ComputedPhysical;
                }
            }

            ParsedBlockPointer RootBp =
                Zfs::DecodeBlockPointer(ActiveUb.RootBlockPointer, UbBe);
            MO_UINT64 MosType = 0;
            ParsedDnode MosMetaDnode;
            if (!this->ReadObjectSetFromBlockPointer(
                RootBp,
                &MosType,
                MosMetaDnode) ||
                ZFS_DMU_OST_META != MosType)
            {
                this->Close();
                return S_FALSE;
            }

            ParsedDnode ObjDirDnode;
            std::vector<ZapAttribute> ObjDirAttrs;
            MO_UINT64 RootDslDirId = 0;
            if (!this->ReadObjectDnode(
                MosMetaDnode,
                ZFS_MOS_OBJECT_DIRECTORY_ID,
                ObjDirDnode) ||
                !this->EnumerateZapObject(ObjDirDnode, ObjDirAttrs) ||
                !Zfs::FindZapUInt64(
                    ObjDirAttrs,
                    ZFS_MOS_ROOT_DATASET_KEY,
                    &RootDslDirId) ||
                0 == RootDslDirId)
            {
                this->Close();
                return S_FALSE;
            }

            if (this->m_VolumeName.empty())
            {
                MO_UINT64 ConfigObjId = 0;
                ParsedDnode ConfigDnode;
                if (Zfs::FindZapUInt64(
                    ObjDirAttrs,
                    ZFS_MOS_CONFIG_KEY,
                    &ConfigObjId) &&
                    this->ReadObjectDnode(
                        MosMetaDnode,
                        ConfigObjId,
                        ConfigDnode))
                {
                    const std::uint8_t* ConfigBonus =
                        Zfs::GetDnodeBonusPointer(ConfigDnode);
                    if (ConfigBonus &&
                        Zfs::GetDnodeBonusLength(ConfigDnode) >=
                            sizeof(MO_UINT64))
                    {
                        std::uint64_t NvSize = Zfs::ReadUInt64(
                            ConfigBonus,
                            ConfigDnode.IsBigEndian);
                        std::vector<std::uint8_t> NvBytes;
                        LabelConfigInfo MosConfig;
                        if (this->ReadObjectBytes(
                            ConfigDnode,
                            NvSize,
                            true,
                            NvBytes) &&
                            Zfs::ParsePackedNvlistBuffer(
                                NvBytes.data(),
                                NvBytes.size(),
                                MosConfig))
                        {
                            this->m_VolumeName = MosConfig.PoolName;
                        }
                    }
                }
            }

            std::unordered_set<std::uint64_t> VisitedDslDirs;
            if (!this->TraverseDslDirectory(
                MosMetaDnode,
                RootDslDirId,
                std::string(),
                0,
                VisitedDslDirs))
            {
                this->Close();
                return S_FALSE;
            }

            this->m_IsInitialized = true;
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE Close()
        {
            this->m_IsInitialized = false;
            this->m_PoolVersion = 0;
            this->m_PhysicalSize = 0;
            this->m_AllocatableSize = 0;
            this->m_FreeSpace = 0;
            this->m_HasFreeSpace = false;
            this->m_HasModifiedTime = false;
            this->m_ModifiedTime = {};
            this->m_VolumeName.clear();
            this->m_LocalTopVdevId = 0;
            this->m_Items.clear();
            this->m_DirectoryPaths.clear();
            this->m_BlockCache.clear();
            if (this->m_FileStream)
            {
                this->m_FileStream->Release();
                this->m_FileStream = nullptr;
            }
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE GetNumberOfItems(
            _Out_ PUINT32 NumItems)
        {
            if (!this->m_IsInitialized)
            {
                return S_FALSE;
            }
            if (!NumItems)
            {
                return E_INVALIDARG;
            }

            *NumItems = static_cast<UINT32>(this->m_Items.size());
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE GetProperty(
            _In_ UINT32 Index,
            _In_ PROPID PropId,
            _Inout_ LPPROPVARIANT Value)
        {
            if (!this->m_IsInitialized)
            {
                return S_FALSE;
            }
            if (!Value)
            {
                return E_INVALIDARG;
            }

            ::PropVariantClear(Value);
            if (!(Index < this->m_Items.size()))
            {
                return E_INVALIDARG;
            }

            ZfsArchiveItem const& Item = this->m_Items[Index];
            switch (PropId)
            {
            case SevenZipArchivePath:
            {
                std::wstring WidePath =
                    Mile::ToWideString(CP_UTF8, Item.Path);
                Value->bstrVal = ::SysAllocStringLen(
                    WidePath.data(),
                    static_cast<UINT>(WidePath.size()));
                if (!Value->bstrVal)
                {
                    return E_OUTOFMEMORY;
                }
                Value->vt = VT_BSTR;
                break;
            }
            case SevenZipArchiveIsDirectory:
            {
                Value->boolVal =
                    Item.IsDirectory ? VARIANT_TRUE : VARIANT_FALSE;
                Value->vt = VT_BOOL;
                break;
            }
            case SevenZipArchiveSize:
            {
                if (!Item.IsDirectory)
                {
                    Value->uhVal.QuadPart = Item.Size;
                    Value->vt = VT_UI8;
                }
                break;
            }
            case SevenZipArchivePackSize:
            {
                if (!Item.IsDirectory)
                {
                    Value->uhVal.QuadPart = Item.PackSize;
                    Value->vt = VT_UI8;
                }
                break;
            }
            case SevenZipArchiveCreationTime:
            {
                if (Item.HasCreationTime)
                {
                    Value->filetime = Item.CreationTime;
                    Value->vt = VT_FILETIME;
                }
                break;
            }
            case SevenZipArchiveAccessTime:
            {
                if (Item.HasAccessTime)
                {
                    Value->filetime = Item.AccessTime;
                    Value->vt = VT_FILETIME;
                }
                break;
            }
            case SevenZipArchiveModifiedTime:
            {
                if (Item.HasModifiedTime)
                {
                    Value->filetime = Item.ModifiedTime;
                    Value->vt = VT_FILETIME;
                }
                break;
            }
            case SevenZipArchiveMetadataChangedTime:
            {
                if (Item.HasChangeTime)
                {
                    Value->filetime = Item.ChangeTime;
                    Value->vt = VT_FILETIME;
                }
                break;
            }
            case SevenZipArchivePosixAttributes:
            {
                if (0 != Item.Mode)
                {
                    Value->ulVal = Item.Mode;
                    Value->vt = VT_UI4;
                }
                break;
            }
            case SevenZipArchiveSymbolicLink:
            {
                if (Item.IsSymbolicLink && !Item.SymbolicLinkTarget.empty())
                {
                    std::wstring WideTarget = Mile::ToWideString(
                        CP_UTF8,
                        Item.SymbolicLinkTarget);
                    Value->bstrVal = ::SysAllocStringLen(
                        WideTarget.data(),
                        static_cast<UINT>(WideTarget.size()));
                    if (!Value->bstrVal)
                    {
                        return E_OUTOFMEMORY;
                    }
                    Value->vt = VT_BSTR;
                }
                break;
            }
            case SevenZipArchiveLinks:
            {
                if (0 != Item.Links)
                {
                    Value->uhVal.QuadPart = Item.Links;
                    Value->vt = VT_UI8;
                }
                break;
            }
            case SevenZipArchiveInode:
            {
                if (0 != Item.Inode)
                {
                    Value->uhVal.QuadPart = Item.Inode;
                    Value->vt = VT_UI8;
                }
                break;
            }
            case SevenZipArchiveUserId:
            {
                Value->ulVal = Item.UserId;
                Value->vt = VT_UI4;
                break;
            }
            case SevenZipArchiveGroupId:
            {
                Value->ulVal = Item.GroupId;
                Value->vt = VT_UI4;
                break;
            }
            default:
                break;
            }

            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE Extract(
            _In_opt_ const PUINT32 Indices,
            _In_ UINT32 NumItems,
            _In_ BOOL TestMode,
            _In_ IArchiveExtractCallback* ExtractCallback)
        {
            if (!this->m_IsInitialized)
            {
                return S_FALSE;
            }
            if (!ExtractCallback)
            {
                return E_INVALIDARG;
            }

            const bool AllFilesMode = (static_cast<UINT32>(-1) == NumItems);
            if (AllFilesMode)
            {
                NumItems = static_cast<UINT32>(this->m_Items.size());
            }
            else if (0 != NumItems && !Indices)
            {
                return E_INVALIDARG;
            }

            UINT64 TotalSize = 0;
            for (UINT32 i = 0; i < NumItems; ++i)
            {
                UINT32 ActualIndex = AllFilesMode ? i : Indices[i];
                if (!(ActualIndex < this->m_Items.size()))
                {
                    return E_INVALIDARG;
                }
                ZfsArchiveItem const& Item = this->m_Items[ActualIndex];
                if (!Item.IsDirectory)
                {
                    MO_UINT64 UpdatedTotal = 0;
                    TotalSize = ::MoMileFixedIntegerCheckedAddition64(
                        &UpdatedTotal,
                        MO_FALSE,
                        TotalSize,
                        Item.Size)
                        ? UpdatedTotal
                        : MO_UINT64_MAX;
                }
            }

            HRESULT hr = ExtractCallback->SetTotal(TotalSize);
            if (FAILED(hr))
            {
                return hr;
            }

            const INT32 AskMode = TestMode
                ? SevenZipExtractAskModeTest
                : SevenZipExtractAskModeExtract;

            UINT64 Completed = 0;
            for (UINT32 i = 0; i < NumItems; ++i)
            {
                UINT32 ActualIndex = AllFilesMode ? i : Indices[i];
                ZfsArchiveItem const& Item = this->m_Items[ActualIndex];

                hr = ExtractCallback->SetCompleted(&Completed);
                if (FAILED(hr))
                {
                    return hr;
                }

                ISequentialOutStream* OutputStream = nullptr;
                hr = ExtractCallback->GetStream(
                    ActualIndex,
                    &OutputStream,
                    AskMode);
                if (FAILED(hr))
                {
                    return hr;
                }

                if (!Item.IsDirectory && !OutputStream && !TestMode)
                {
                    MO_UINT64 UpdatedCompleted = 0;
                    Completed = ::MoMileFixedIntegerCheckedAddition64(
                        &UpdatedCompleted,
                        MO_FALSE,
                        Completed,
                        Item.Size)
                        ? UpdatedCompleted
                        : MO_UINT64_MAX;
                    continue;
                }

                hr = ExtractCallback->PrepareOperation(AskMode);
                if (FAILED(hr))
                {
                    if (OutputStream)
                    {
                        OutputStream->Release();
                    }
                    return hr;
                }

                INT32 OperationResult = SevenZipExtractOperationResultSuccess;
                HRESULT ExtractHr = this->ExtractItemData(
                    Item,
                    OutputStream,
                    &OperationResult);
                if (OutputStream)
                {
                    OutputStream->Release();
                    OutputStream = nullptr;
                }
                if (FAILED(ExtractHr))
                {
                    return ExtractHr;
                }

                hr = ExtractCallback->SetOperationResult(OperationResult);
                if (FAILED(hr))
                {
                    return hr;
                }

                if (!Item.IsDirectory)
                {
                    MO_UINT64 UpdatedCompleted = 0;
                    Completed = ::MoMileFixedIntegerCheckedAddition64(
                        &UpdatedCompleted,
                        MO_FALSE,
                        Completed,
                        Item.Size)
                        ? UpdatedCompleted
                        : MO_UINT64_MAX;
                }
            }

            return ExtractCallback->SetCompleted(&Completed);
        }

        HRESULT STDMETHODCALLTYPE GetArchiveProperty(
            _In_ PROPID PropId,
            _Inout_ LPPROPVARIANT Value)
        {
            if (!Value)
            {
                return E_INVALIDARG;
            }

            ::PropVariantClear(Value);
            if (!this->m_IsInitialized)
            {
                return S_OK;
            }

            switch (PropId)
            {
            case SevenZipArchiveFileSystem:
            {
                std::wstring Name = Mile::FormatWideString(
                    L"ZFS v%llu",
                    static_cast<unsigned long long>(this->m_PoolVersion));
                Value->bstrVal = ::SysAllocStringLen(
                    Name.data(),
                    static_cast<UINT>(Name.size()));
                if (!Value->bstrVal)
                {
                    return E_OUTOFMEMORY;
                }
                Value->vt = VT_BSTR;
                break;
            }
            case SevenZipArchiveVolumeName:
            {
                if (!this->m_VolumeName.empty())
                {
                    std::wstring WideName = Mile::ToWideString(
                        CP_UTF8,
                        this->m_VolumeName);
                    Value->bstrVal = ::SysAllocStringLen(
                        WideName.data(),
                        static_cast<UINT>(WideName.size()));
                    if (!Value->bstrVal)
                    {
                        return E_OUTOFMEMORY;
                    }
                    Value->vt = VT_BSTR;
                }
                break;
            }
            case SevenZipArchivePhysicalSize:
            {
                Value->uhVal.QuadPart = this->m_PhysicalSize;
                Value->vt = VT_UI8;
                break;
            }
            case SevenZipArchiveFreeSpace:
            {
                if (this->m_HasFreeSpace)
                {
                    Value->uhVal.QuadPart = this->m_FreeSpace;
                    Value->vt = VT_UI8;
                }
                break;
            }
            case SevenZipArchiveModifiedTime:
            {
                if (this->m_HasModifiedTime)
                {
                    Value->filetime = this->m_ModifiedTime;
                    Value->vt = VT_FILETIME;
                }
                break;
            }
            case SevenZipArchiveUnpackVersion:
            {
                Value->uhVal.QuadPart = this->m_PoolVersion;
                Value->vt = VT_UI8;
                break;
            }
            default:
                break;
            }

            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE GetNumberOfProperties(
            _Out_ PUINT32 NumProps)
        {
            if (!NumProps)
            {
                return E_INVALIDARG;
            }

            *NumProps = static_cast<UINT32>(g_PropertyItemsCount);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE GetPropertyInfo(
            _In_ UINT32 Index,
            _Out_ BSTR* Name,
            _Out_ PROPID* PropId,
            _Out_ VARTYPE* VarType)
        {
            if (!(Index < g_PropertyItemsCount))
            {
                return E_INVALIDARG;
            }
            if (!Name || !PropId || !VarType)
            {
                return E_INVALIDARG;
            }

            *Name = nullptr;
            *PropId = g_PropertyItems[Index].Property;
            *VarType = g_PropertyItems[Index].Type;
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE GetNumberOfArchiveProperties(
            _Out_ PUINT32 NumProps)
        {
            if (!NumProps)
            {
                return E_INVALIDARG;
            }

            *NumProps = static_cast<UINT32>(g_ArchivePropertyItemsCount);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE GetArchivePropertyInfo(
            _In_ UINT32 Index,
            _Out_ BSTR* Name,
            _Out_ PROPID* PropId,
            _Out_ VARTYPE* VarType)
        {
            if (!(Index < g_ArchivePropertyItemsCount))
            {
                return E_INVALIDARG;
            }
            if (!Name || !PropId || !VarType)
            {
                return E_INVALIDARG;
            }

            *Name = nullptr;
            *PropId = g_ArchivePropertyItems[Index].Property;
            *VarType = g_ArchivePropertyItems[Index].Type;
            return S_OK;
        }
    };

    IInArchive* CreateZfs()
    {
        return new Zfs();
    }
}
