#include "ClrMetadataReader.h"

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace AssemblyVersionShellExt
{
    namespace
    {
        constexpr uint32_t ClrHeaderDirectoryIndex = 14;
        constexpr uint32_t MaxSections = 96;
        constexpr uint32_t MetadataRootReadSize = 1024;
        constexpr uint32_t TableCount = 64;
        constexpr uint32_t AssemblyTable = 0x20;

        class FileReader
        {
        public:
            explicit FileReader(const wchar_t* path) noexcept
            {
                m_handle = ::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, nullptr);
                LARGE_INTEGER size{};
                if (m_handle != INVALID_HANDLE_VALUE && ::GetFileSizeEx(m_handle, &size))
                {
                    m_size = static_cast<uint64_t>(size.QuadPart);
                }
            }

            ~FileReader()
            {
                if (m_handle != INVALID_HANDLE_VALUE)
                {
                    ::CloseHandle(m_handle);
                }
            }

            FileReader(const FileReader&) = delete;
            FileReader& operator=(const FileReader&) = delete;

            bool IsOpen() const noexcept { return m_handle != INVALID_HANDLE_VALUE && m_size > 0; }
            uint64_t Size() const noexcept { return m_size; }

            // Reads exactly `length` bytes at `offset`; fails if the range is outside the file.
            bool Read(uint64_t offset, void* buffer, uint32_t length) const noexcept
            {
                if (length == 0 || offset > m_size || length > m_size - offset)
                {
                    return false;
                }
                OVERLAPPED overlapped{};
                overlapped.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
                overlapped.OffsetHigh = static_cast<DWORD>(offset >> 32);
                DWORD read = 0;
                return ::ReadFile(m_handle, buffer, length, &read, &overlapped) && read == length;
            }

        private:
            HANDLE m_handle = INVALID_HANDLE_VALUE;
            uint64_t m_size = 0;
        };

        // Little-endian accessors with bounds checks against a byte buffer.
        class Span
        {
        public:
            Span(const uint8_t* data, size_t size) noexcept : m_data(data), m_size(size) {}

            bool Has(size_t offset, size_t length) const noexcept
            {
                return offset <= m_size && length <= m_size - offset;
            }

            bool U8(size_t offset, uint32_t& value) const noexcept
            {
                if (!Has(offset, 1)) return false;
                value = m_data[offset];
                return true;
            }

            bool U16(size_t offset, uint32_t& value) const noexcept
            {
                if (!Has(offset, 2)) return false;
                value = static_cast<uint32_t>(m_data[offset]) | (static_cast<uint32_t>(m_data[offset + 1]) << 8);
                return true;
            }

            bool U32(size_t offset, uint32_t& value) const noexcept
            {
                if (!Has(offset, 4)) return false;
                value = static_cast<uint32_t>(m_data[offset]) | (static_cast<uint32_t>(m_data[offset + 1]) << 8) |
                        (static_cast<uint32_t>(m_data[offset + 2]) << 16) | (static_cast<uint32_t>(m_data[offset + 3]) << 24);
                return true;
            }

            bool U64(size_t offset, uint64_t& value) const noexcept
            {
                uint32_t low = 0;
                uint32_t high = 0;
                if (!U32(offset, low) || !U32(offset + 4, high)) return false;
                value = static_cast<uint64_t>(low) | (static_cast<uint64_t>(high) << 32);
                return true;
            }

            const uint8_t* Data() const noexcept { return m_data; }
            size_t Size() const noexcept { return m_size; }

        private:
            const uint8_t* m_data;
            size_t m_size;
        };

        struct Section
        {
            uint32_t virtualAddress;
            uint32_t virtualSize;
            uint32_t rawSize;
            uint32_t rawPointer;
        };

        bool RvaToOffset(const std::vector<Section>& sections, uint32_t rva, uint64_t& offset) noexcept
        {
            for (const Section& s : sections)
            {
                const uint64_t extent = s.virtualSize > s.rawSize ? s.virtualSize : s.rawSize;
                if (rva >= s.virtualAddress && rva < static_cast<uint64_t>(s.virtualAddress) + extent)
                {
                    const uint32_t delta = rva - s.virtualAddress;
                    if (delta >= s.rawSize)
                    {
                        return false; // points into uninitialized data
                    }
                    offset = static_cast<uint64_t>(s.rawPointer) + delta;
                    return true;
                }
            }
            return false;
        }

        // Locates the CLR metadata root. Returns false for native images.
        bool FindMetadata(const FileReader& file, uint64_t& metadataOffset, uint32_t& metadataSize) noexcept
        {
            uint8_t dos[64];
            if (!file.Read(0, dos, sizeof(dos))) return false;
            Span dosSpan(dos, sizeof(dos));
            uint32_t magic = 0;
            uint32_t peOffset = 0;
            if (!dosSpan.U16(0, magic) || magic != 0x5A4D) return false; // "MZ"
            if (!dosSpan.U32(0x3C, peOffset)) return false;

            uint8_t peHeader[24]; // signature + IMAGE_FILE_HEADER
            if (!file.Read(peOffset, peHeader, sizeof(peHeader))) return false;
            Span pe(peHeader, sizeof(peHeader));
            uint32_t signature = 0;
            uint32_t sectionCount = 0;
            uint32_t optionalSize = 0;
            if (!pe.U32(0, signature) || signature != 0x00004550) return false; // "PE\0\0"
            if (!pe.U16(6, sectionCount) || !pe.U16(20, optionalSize)) return false;
            if (sectionCount == 0 || sectionCount > MaxSections || optionalSize < 2) return false;

            const uint32_t headersSize = optionalSize + sectionCount * 40;
            std::vector<uint8_t> headers(headersSize);
            if (!file.Read(static_cast<uint64_t>(peOffset) + sizeof(peHeader), headers.data(), headersSize)) return false;
            Span opt(headers.data(), headers.size());

            uint32_t optMagic = 0;
            if (!opt.U16(0, optMagic)) return false;
            size_t rvaCountOffset = 0;
            if (optMagic == 0x10B) rvaCountOffset = 92;      // PE32
            else if (optMagic == 0x20B) rvaCountOffset = 108; // PE32+
            else return false;

            uint32_t rvaCount = 0;
            if (!opt.U32(rvaCountOffset, rvaCount) || rvaCount <= ClrHeaderDirectoryIndex) return false;
            const size_t clrDirOffset = rvaCountOffset + 4 + ClrHeaderDirectoryIndex * 8;
            if (clrDirOffset + 8 > optionalSize) return false;
            uint32_t clrRva = 0;
            uint32_t clrSize = 0;
            if (!opt.U32(clrDirOffset, clrRva) || !opt.U32(clrDirOffset + 4, clrSize)) return false;
            if (clrRva == 0 || clrSize < 16) return false; // native image

            std::vector<Section> sections;
            sections.reserve(sectionCount);
            for (uint32_t i = 0; i < sectionCount; ++i)
            {
                const size_t o = optionalSize + static_cast<size_t>(i) * 40;
                Section s{};
                if (!opt.U32(o + 8, s.virtualSize) || !opt.U32(o + 12, s.virtualAddress) ||
                    !opt.U32(o + 16, s.rawSize) || !opt.U32(o + 20, s.rawPointer))
                {
                    return false;
                }
                sections.push_back(s);
            }

            uint64_t clrOffset = 0;
            if (!RvaToOffset(sections, clrRva, clrOffset)) return false;
            uint8_t cor20[16]; // cb, runtime version, MetaData directory
            if (!file.Read(clrOffset, cor20, sizeof(cor20))) return false;
            Span cor(cor20, sizeof(cor20));
            uint32_t metadataRva = 0;
            if (!cor.U32(8, metadataRva) || !cor.U32(12, metadataSize)) return false;
            if (metadataRva == 0 || metadataSize < 32) return false;
            return RvaToOffset(sections, metadataRva, metadataOffset);
        }

        // Finds the "#~" (or uncompressed "#-") tables stream inside the metadata root.
        bool FindTablesStream(const FileReader& file, uint64_t metadataOffset, uint32_t metadataSize,
            uint64_t& streamOffset, uint32_t& streamSize) noexcept
        {
            uint8_t rootBuffer[MetadataRootReadSize];
            const uint32_t rootSize = metadataSize < MetadataRootReadSize ? metadataSize : MetadataRootReadSize;
            if (!file.Read(metadataOffset, rootBuffer, rootSize)) return false;
            Span root(rootBuffer, rootSize);

            uint32_t signature = 0;
            uint32_t versionLength = 0;
            if (!root.U32(0, signature) || signature != 0x424A5342) return false; // "BSJB"
            if (!root.U32(12, versionLength) || versionLength > 255) return false;

            size_t pos = 16 + versionLength;
            uint32_t streamCount = 0;
            if (!root.U16(pos + 2, streamCount)) return false;
            pos += 4;

            for (uint32_t i = 0; i < streamCount; ++i)
            {
                uint32_t offset = 0;
                uint32_t size = 0;
                if (!root.U32(pos, offset) || !root.U32(pos + 4, size)) return false;
                pos += 8;

                const size_t nameStart = pos;
                size_t nameLength = 0;
                while (true)
                {
                    uint32_t c = 0;
                    if (!root.U8(nameStart + nameLength, c)) return false;
                    if (c == 0) break;
                    if (++nameLength > 32) return false;
                }
                pos = nameStart + ((nameLength + 4) & ~static_cast<size_t>(3)); // includes NUL, 4-byte aligned

                const char* name = reinterpret_cast<const char*>(root.Data() + nameStart);
                if (nameLength == 2 && (std::memcmp(name, "#~", 2) == 0 || std::memcmp(name, "#-", 2) == 0))
                {
                    if (offset > metadataSize || size > metadataSize - offset) return false;
                    streamOffset = metadataOffset + offset;
                    streamSize = size;
                    return true;
                }
            }
            return false;
        }

        enum class Col : uint8_t
        {
            // fixed widths
            B1, B2, B4,
            // heap indexes
            Str, Guid, Blob,
            // coded indexes (ECMA-335 II.24.2.6)
            TypeDefOrRef, HasConstant, HasCustomAttribute, HasFieldMarshal, HasDeclSecurity,
            MemberRefParent, HasSemantics, MethodDefOrRef, MemberForwarded, CustomAttributeType,
            ResolutionScope,
            // simple table indexes
            TField, TMethodDef, TParam, TTypeDef, TEvent, TProperty, TModuleRef,
        };

        struct Widths
        {
            std::array<uint32_t, TableCount> rows{};
            uint32_t str = 2;
            uint32_t guid = 2;
            uint32_t blob = 2;

            uint32_t Table(uint32_t table) const noexcept { return rows[table] < 0x10000 ? 2u : 4u; }

            uint32_t Coded(uint32_t tagBits, std::initializer_list<uint32_t> tables) const noexcept
            {
                uint32_t maxRows = 0;
                for (uint32_t t : tables)
                {
                    if (rows[t] > maxRows) maxRows = rows[t];
                }
                return maxRows < (1u << (16 - tagBits)) ? 2u : 4u;
            }

            uint32_t Of(Col c) const noexcept
            {
                switch (c)
                {
                case Col::B1: return 1;
                case Col::B2: return 2;
                case Col::B4: return 4;
                case Col::Str: return str;
                case Col::Guid: return guid;
                case Col::Blob: return blob;
                case Col::TypeDefOrRef: return Coded(2, { 0x02, 0x01, 0x1B });
                case Col::HasConstant: return Coded(2, { 0x04, 0x08, 0x17 });
                case Col::HasCustomAttribute:
                    return Coded(5, { 0x06, 0x04, 0x01, 0x02, 0x08, 0x09, 0x0A, 0x00, 0x0E, 0x17, 0x14, 0x11,
                                      0x1A, 0x1B, 0x20, 0x23, 0x26, 0x27, 0x28, 0x2A, 0x2C, 0x2B });
                case Col::HasFieldMarshal: return Coded(1, { 0x04, 0x08 });
                case Col::HasDeclSecurity: return Coded(2, { 0x02, 0x06, 0x20 });
                case Col::MemberRefParent: return Coded(3, { 0x02, 0x01, 0x1A, 0x06, 0x1B });
                case Col::HasSemantics: return Coded(1, { 0x14, 0x17 });
                case Col::MethodDefOrRef: return Coded(1, { 0x06, 0x0A });
                case Col::MemberForwarded: return Coded(1, { 0x04, 0x06 });
                case Col::CustomAttributeType: return Coded(3, { 0x06, 0x0A });
                case Col::ResolutionScope: return Coded(2, { 0x00, 0x1A, 0x23, 0x01 });
                case Col::TField: return Table(0x04);
                case Col::TMethodDef: return Table(0x06);
                case Col::TParam: return Table(0x08);
                case Col::TTypeDef: return Table(0x02);
                case Col::TEvent: return Table(0x14);
                case Col::TProperty: return Table(0x17);
                case Col::TModuleRef: return Table(0x1A);
                }
                return 0;
            }

            uint64_t RowSize(std::initializer_list<Col> columns) const noexcept
            {
                uint64_t size = 0;
                for (Col c : columns) size += Of(c);
                return size;
            }

            // Row size of tables 0x00..0x1F, i.e. all tables physically stored before Assembly.
            uint64_t RowSizeOf(uint32_t table) const noexcept
            {
                using C = Col;
                switch (table)
                {
                case 0x00: return RowSize({ C::B2, C::Str, C::Guid, C::Guid, C::Guid });                 // Module
                case 0x01: return RowSize({ C::ResolutionScope, C::Str, C::Str });                       // TypeRef
                case 0x02: return RowSize({ C::B4, C::Str, C::Str, C::TypeDefOrRef, C::TField, C::TMethodDef }); // TypeDef
                case 0x03: return RowSize({ C::TField });                                                // FieldPtr
                case 0x04: return RowSize({ C::B2, C::Str, C::Blob });                                   // Field
                case 0x05: return RowSize({ C::TMethodDef });                                            // MethodPtr
                case 0x06: return RowSize({ C::B4, C::B2, C::B2, C::Str, C::Blob, C::TParam });          // MethodDef
                case 0x07: return RowSize({ C::TParam });                                                // ParamPtr
                case 0x08: return RowSize({ C::B2, C::B2, C::Str });                                     // Param
                case 0x09: return RowSize({ C::TTypeDef, C::TypeDefOrRef });                             // InterfaceImpl
                case 0x0A: return RowSize({ C::MemberRefParent, C::Str, C::Blob });                      // MemberRef
                case 0x0B: return RowSize({ C::B2, C::HasConstant, C::Blob });                           // Constant
                case 0x0C: return RowSize({ C::HasCustomAttribute, C::CustomAttributeType, C::Blob });   // CustomAttribute
                case 0x0D: return RowSize({ C::HasFieldMarshal, C::Blob });                              // FieldMarshal
                case 0x0E: return RowSize({ C::B2, C::HasDeclSecurity, C::Blob });                       // DeclSecurity
                case 0x0F: return RowSize({ C::B2, C::B4, C::TTypeDef });                                // ClassLayout
                case 0x10: return RowSize({ C::B4, C::TField });                                         // FieldLayout
                case 0x11: return RowSize({ C::Blob });                                                  // StandAloneSig
                case 0x12: return RowSize({ C::TTypeDef, C::TEvent });                                   // EventMap
                case 0x13: return RowSize({ C::TEvent });                                                // EventPtr
                case 0x14: return RowSize({ C::B2, C::Str, C::TypeDefOrRef });                           // Event
                case 0x15: return RowSize({ C::TTypeDef, C::TProperty });                                // PropertyMap
                case 0x16: return RowSize({ C::TProperty });                                             // PropertyPtr
                case 0x17: return RowSize({ C::B2, C::Str, C::Blob });                                   // Property
                case 0x18: return RowSize({ C::B2, C::TMethodDef, C::HasSemantics });                    // MethodSemantics
                case 0x19: return RowSize({ C::TTypeDef, C::MethodDefOrRef, C::MethodDefOrRef });        // MethodImpl
                case 0x1A: return RowSize({ C::Str });                                                   // ModuleRef
                case 0x1B: return RowSize({ C::Blob });                                                  // TypeSpec
                case 0x1C: return RowSize({ C::B2, C::MemberForwarded, C::Str, C::TModuleRef });         // ImplMap
                case 0x1D: return RowSize({ C::B4, C::TField });                                         // FieldRVA
                case 0x1E: return RowSize({ C::B4, C::B4 });                                             // ENCLog
                case 0x1F: return RowSize({ C::B4 });                                                    // ENCMap
                }
                return 0;
            }
        };

        bool ReadAssemblyRow(const FileReader& file, uint64_t streamOffset, uint32_t streamSize,
            uint32_t (&version)[4]) noexcept
        {
            // Header (24 bytes) + up to 64 row counts + optional 4 bytes extra data.
            constexpr uint32_t maxHeader = 24 + TableCount * 4 + 4;
            uint8_t headerBuffer[maxHeader];
            const uint32_t headerRead = streamSize < maxHeader ? streamSize : maxHeader;
            if (headerRead < 24 || !file.Read(streamOffset, headerBuffer, headerRead)) return false;
            Span header(headerBuffer, headerRead);

            uint32_t heapSizes = 0;
            uint64_t valid = 0;
            if (!header.U8(6, heapSizes) || !header.U64(8, valid)) return false;
            if ((valid & (1ull << AssemblyTable)) == 0) return false; // netmodule: no Assembly row

            Widths w;
            w.str = (heapSizes & 0x01) ? 4 : 2;
            w.guid = (heapSizes & 0x02) ? 4 : 2;
            w.blob = (heapSizes & 0x04) ? 4 : 2;

            size_t pos = 24;
            for (uint32_t t = 0; t < TableCount; ++t)
            {
                if (valid & (1ull << t))
                {
                    if (!header.U32(pos, w.rows[t])) return false;
                    pos += 4;
                }
            }
            if (heapSizes & 0x40) pos += 4; // extra data
            if (w.rows[AssemblyTable] == 0) return false;

            uint64_t rowOffset = pos;
            for (uint32_t t = 0; t < AssemblyTable; ++t)
            {
                rowOffset += static_cast<uint64_t>(w.rows[t]) * w.RowSizeOf(t);
                if (rowOffset > streamSize) return false;
            }

            uint8_t row[12]; // HashAlgId, Major, Minor, Build, Revision
            if (rowOffset + sizeof(row) > streamSize) return false;
            if (!file.Read(streamOffset + rowOffset, row, sizeof(row))) return false;
            Span r(row, sizeof(row));
            return r.U16(4, version[0]) && r.U16(6, version[1]) && r.U16(8, version[2]) && r.U16(10, version[3]);
        }
    }

    bool TryReadAssemblyVersion(const wchar_t* path, std::wstring& version) noexcept
    {
        try
        {
            if (path == nullptr || *path == L'\0') return false;
            FileReader file(path);
            if (!file.IsOpen()) return false;

            uint64_t metadataOffset = 0;
            uint32_t metadataSize = 0;
            if (!FindMetadata(file, metadataOffset, metadataSize)) return false;

            uint64_t streamOffset = 0;
            uint32_t streamSize = 0;
            if (!FindTablesStream(file, metadataOffset, metadataSize, streamOffset, streamSize)) return false;

            uint32_t v[4] = {};
            if (!ReadAssemblyRow(file, streamOffset, streamSize, v)) return false;

            version = std::to_wstring(v[0]) + L'.' + std::to_wstring(v[1]) + L'.' + std::to_wstring(v[2]) + L'.' +
                      std::to_wstring(v[3]);
            return true;
        }
        catch (...)
        {
            return false;
        }
    }
}
