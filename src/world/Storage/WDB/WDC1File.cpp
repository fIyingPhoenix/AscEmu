/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "WDC1File.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>
#include <type_traits>
#include <utility>

namespace WDB
{
    namespace
    {
        constexpr uint32_t WDC1Signature = 0x31434457; // WDC1

        constexpr uint64_t HeaderSize = 84U;
        constexpr uint64_t FieldStructureEntrySize = 4U;
        constexpr uint64_t FieldStorageEntrySize = 24U;
        constexpr uint64_t CopyTableEntrySize = 8U;
        constexpr uint64_t CommonDataEntrySize = 8U;

        constexpr uint16_t FlagOffsetMap = 0x1;

        template <typename T>
        bool readPod(std::vector<uint8_t> const& data, size_t& offset, T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            if (offset > data.size() || data.size() - offset < sizeof(T))
                return false;

            std::memcpy(&value, data.data() + offset, sizeof(T));
            offset += sizeof(T);
            return true;
        }

        bool fail(std::string* error, std::string const& message)
        {
            if (error)
                *error = message;
            return false;
        }

        bool failHash(std::string* error, char const* what, std::string const& filename, uint32_t expected, uint32_t found)
        {
            std::ostringstream out;
            out << what << " mismatch in " << filename << ": expected 0x" << std::hex << expected << ", got 0x" << found;
            return fail(error, out.str());
        }
    }

    bool WDC1File::load(std::string const& filename, WDC1TableSchema const& schema, std::string* error)
    {
        reset();
        if (parse(filename, schema, error))
            return true;

        // nothing of a file that is refused half way stays readable
        reset();
        return false;
    }

    void WDC1File::reset()
    {
        m_header = {};
        m_fileData.clear();
        m_columns.clear();
        m_palletValues.clear();
        m_commonValues.clear();
        m_records.clear();
        m_recordIndexById.clear();
        m_stringTableOffset = 0;
    }

    bool WDC1File::parse(std::string const& filename, WDC1TableSchema const& schema, std::string* error)
    {
        std::ifstream stream(filename, std::ios::binary | std::ios::ate);
        if (!stream)
            return fail(error, "file does not exist: " + filename);

        std::streamsize const streamSize = stream.tellg();
        if (streamSize <= 0)
            return fail(error, "file is empty: " + filename);

        stream.seekg(0, std::ios::beg);
        m_fileData.resize(static_cast<size_t>(streamSize));
        if (!stream.read(reinterpret_cast<char*>(m_fileData.data()), streamSize))
            return fail(error, "unable to read file: " + filename);

        size_t offset = 0;
        if (!readPod(m_fileData, offset, m_header.signature))
            return fail(error, "truncated WDC1 header in " + filename);

        if (m_header.signature != WDC1Signature)
            return fail(error, "invalid signature (expected WDC1) in " + filename);

        if (!readPod(m_fileData, offset, m_header.recordCount)
            || !readPod(m_fileData, offset, m_header.fieldCount)
            || !readPod(m_fileData, offset, m_header.recordSize)
            || !readPod(m_fileData, offset, m_header.stringTableSize)
            || !readPod(m_fileData, offset, m_header.tableHash)
            || !readPod(m_fileData, offset, m_header.layoutHash)
            || !readPod(m_fileData, offset, m_header.minId)
            || !readPod(m_fileData, offset, m_header.maxId)
            || !readPod(m_fileData, offset, m_header.locale)
            || !readPod(m_fileData, offset, m_header.copyTableSize)
            || !readPod(m_fileData, offset, m_header.flags)
            || !readPod(m_fileData, offset, m_header.indexField)
            || !readPod(m_fileData, offset, m_header.totalFieldCount)
            || !readPod(m_fileData, offset, m_header.packedDataOffset)
            || !readPod(m_fileData, offset, m_header.lookupColumnCount)
            || !readPod(m_fileData, offset, m_header.offsetMapOffset)
            || !readPod(m_fileData, offset, m_header.idListSize)
            || !readPod(m_fileData, offset, m_header.fieldStorageInfoSize)
            || !readPod(m_fileData, offset, m_header.commonDataSize)
            || !readPod(m_fileData, offset, m_header.palletDataSize)
            || !readPod(m_fileData, offset, m_header.relationshipDataSize))
        {
            return fail(error, "truncated WDC1 header in " + filename);
        }

        if (m_header.tableHash != schema.tableHash)
            return failHash(error, "table hash", filename, schema.tableHash, m_header.tableHash);
        if (m_header.layoutHash != schema.layoutHash)
            return failHash(error, "layout hash", filename, schema.layoutHash, m_header.layoutHash);
        if (m_header.fieldCount != schema.fieldCount || m_header.totalFieldCount != schema.fieldCount)
            return fail(error, "field count mismatch in " + filename);

        // records of a variable size and parent ids are not read: such a file is refused as a whole
        if ((m_header.flags & FlagOffsetMap) != 0 || m_header.offsetMapOffset != 0)
            return fail(error, "WDC1 offset map is not supported in " + filename);
        if (m_header.lookupColumnCount != 0 || m_header.relationshipDataSize != 0)
            return fail(error, "WDC1 relationship data is not supported in " + filename);
        if (m_header.recordCount != 0 && m_header.recordSize == 0)
            return fail(error, "WDC1 record size is 0 in " + filename);

        // The parts of the file follow each other in this order. Every size is a 32 bit value,
        // the sums are kept in 64 bit and cannot wrap.
        uint64_t const fileSize = m_fileData.size();
        uint64_t const recordsOffset = HeaderSize + static_cast<uint64_t>(m_header.fieldCount) * FieldStructureEntrySize;
        uint64_t const stringsOffset = recordsOffset + static_cast<uint64_t>(m_header.recordCount) * m_header.recordSize;
        uint64_t const idListOffset = stringsOffset + m_header.stringTableSize;
        uint64_t const copyTableOffset = idListOffset + m_header.idListSize;
        uint64_t const storageInfoOffset = copyTableOffset + m_header.copyTableSize;
        uint64_t const palletOffset = storageInfoOffset + m_header.fieldStorageInfoSize;
        uint64_t const commonOffset = palletOffset + m_header.palletDataSize;
        uint64_t const dataEnd = commonOffset + m_header.commonDataSize;
        if (dataEnd > fileSize)
            return fail(error, "WDC1 data is outside file in " + filename);

        bool const hasIdList = m_header.idListSize != 0;
        if (hasIdList && m_header.idListSize != static_cast<uint64_t>(m_header.recordCount) * sizeof(uint32_t))
            return fail(error, "WDC1 id list has unexpected size in " + filename);
        if (!hasIdList && m_header.indexField >= m_header.fieldCount)
            return fail(error, "WDC1 index field is not a field of " + filename);
        if ((m_header.copyTableSize % CopyTableEntrySize) != 0)
            return fail(error, "WDC1 copy table has unexpected size in " + filename);
        if (m_header.fieldStorageInfoSize != static_cast<uint64_t>(m_header.fieldCount) * FieldStorageEntrySize)
            return fail(error, "WDC1 field storage info has unexpected size in " + filename);

        uint64_t const recordBits = static_cast<uint64_t>(m_header.recordSize) * 8U;

        m_columns.resize(m_header.fieldCount);
        m_palletValues.resize(m_header.fieldCount);
        m_commonValues.resize(m_header.fieldCount);

        size_t structureCursor = static_cast<size_t>(HeaderSize);
        size_t storageCursor = static_cast<size_t>(storageInfoOffset);
        uint64_t palletCursor = palletOffset;
        uint64_t commonCursor = commonOffset;

        for (uint32_t field = 0; field < m_header.fieldCount; ++field)
        {
            // 32 minus the bits of one element, and the byte of the record the field starts at
            int16_t unusedBits = 0;
            uint16_t position = 0;
            if (!readPod(m_fileData, structureCursor, unusedBits) || !readPod(m_fileData, structureCursor, position))
                return fail(error, "truncated WDC1 field structure in " + filename);

            ColumnMeta& column = m_columns[field];
            uint32_t compression = 0;
            if (!readPod(m_fileData, storageCursor, column.bitOffset)
                || !readPod(m_fileData, storageCursor, column.bitSize)
                || !readPod(m_fileData, storageCursor, column.additionalDataSize)
                || !readPod(m_fileData, storageCursor, compression)
                || !readPod(m_fileData, storageCursor, column.value1)
                || !readPod(m_fileData, storageCursor, column.value2)
                || !readPod(m_fileData, storageCursor, column.value3))
            {
                return fail(error, "truncated WDC1 field storage info in " + filename);
            }

            if (compression > static_cast<uint32_t>(WDC1CompressionType::PalletArray))
                return fail(error, "unknown WDC1 compression type in " + filename);
            column.compression = static_cast<WDC1CompressionType>(compression);

            uint64_t const columnEndBit = static_cast<uint64_t>(column.bitOffset) + column.bitSize;

            switch (column.compression)
            {
                case WDC1CompressionType::None:
                {
                    int32_t const elementBits = 32 - static_cast<int32_t>(unusedBits);
                    if (elementBits < 8 || elementBits > 64 || (elementBits % 8) != 0)
                        return fail(error, "unsupported WDC1 field size in " + filename);

                    uint32_t const elementBitCount = static_cast<uint32_t>(elementBits);
                    if ((column.bitOffset % 8U) != 0 || column.bitSize == 0 || (column.bitSize % elementBitCount) != 0
                        || columnEndBit > recordBits || static_cast<uint32_t>(position) != column.bitOffset / 8U)
                    {
                        return fail(error, "invalid WDC1 field position in " + filename);
                    }

                    column.elementSize = elementBitCount / 8U;
                    break;
                }
                case WDC1CompressionType::BitPacked:
                {
                    if (column.bitSize == 0 || column.bitSize > 64 || columnEndBit > recordBits)
                        return fail(error, "invalid WDC1 bit-packed field in " + filename);
                    break;
                }
                case WDC1CompressionType::CommonData:
                {
                    if ((column.additionalDataSize % CommonDataEntrySize) != 0 || commonCursor + column.additionalDataSize > dataEnd)
                        return fail(error, "invalid WDC1 common data size in " + filename);

                    size_t cursor = static_cast<size_t>(commonCursor);
                    auto& values = m_commonValues[field];
                    for (uint64_t i = 0; i < column.additionalDataSize / CommonDataEntrySize; ++i)
                    {
                        uint32_t id = 0;
                        uint32_t value = 0;
                        if (!readPod(m_fileData, cursor, id) || !readPod(m_fileData, cursor, value))
                            return fail(error, "truncated WDC1 common data in " + filename);
                        values[id] = value;
                    }
                    commonCursor += column.additionalDataSize;
                    break;
                }
                case WDC1CompressionType::Pallet:
                case WDC1CompressionType::PalletArray:
                {
                    if (column.bitSize == 0 || column.bitSize > 32 || columnEndBit > recordBits)
                        return fail(error, "invalid WDC1 pallet field in " + filename);
                    if (column.compression == WDC1CompressionType::PalletArray && column.value3 == 0)
                        return fail(error, "invalid WDC1 pallet array size in " + filename);
                    if ((column.additionalDataSize % sizeof(uint32_t)) != 0 || palletCursor + column.additionalDataSize > commonOffset)
                        return fail(error, "invalid WDC1 pallet data size in " + filename);

                    size_t cursor = static_cast<size_t>(palletCursor);
                    auto& values = m_palletValues[field];
                    values.resize(column.additionalDataSize / sizeof(uint32_t));
                    for (uint32_t& value : values)
                    {
                        if (!readPod(m_fileData, cursor, value))
                            return fail(error, "truncated WDC1 pallet data in " + filename);
                    }
                    palletCursor += column.additionalDataSize;
                    break;
                }
            }
        }

        if (palletCursor != commonOffset || commonCursor != dataEnd)
            return fail(error, "WDC1 pallet or common data size does not match the fields in " + filename);

        // the id of a record without an id list is read from its index field, a common data column has no value before the id is known
        if (!hasIdList && m_columns[m_header.indexField].compression == WDC1CompressionType::CommonData)
            return fail(error, "unsupported WDC1 index field in " + filename);

        m_stringTableOffset = static_cast<size_t>(stringsOffset);

        size_t const copyCount = static_cast<size_t>(m_header.copyTableSize / CopyTableEntrySize);
        m_records.reserve(static_cast<size_t>(m_header.recordCount) + copyCount);
        m_recordIndexById.reserve(static_cast<size_t>(m_header.recordCount) + copyCount);

        size_t idCursor = static_cast<size_t>(idListOffset);
        for (uint32_t record = 0; record < m_header.recordCount; ++record)
        {
            RecordRef ref;
            ref.offset = static_cast<size_t>(recordsOffset + static_cast<uint64_t>(record) * m_header.recordSize);
            m_records.push_back(ref);

            uint32_t id = 0;
            if (hasIdList)
            {
                if (!readPod(m_fileData, idCursor, id))
                    return fail(error, "truncated WDC1 id list in " + filename);
            }
            else
            {
                uint64_t raw = 0;
                if (!readRaw(record, m_header.indexField, 0, raw))
                    return fail(error, "unreadable WDC1 index field in " + filename);
                id = static_cast<uint32_t>(raw);
            }

            m_records[record].id = id;
            m_records[record].dataId = id;
            if (!m_recordIndexById.emplace(id, record).second)
                return fail(error, "WDC1 record id is listed twice in " + filename);
        }

        // a copy is a record with an id of its own and the bytes of another record
        size_t copyCursor = static_cast<size_t>(copyTableOffset);
        for (size_t i = 0; i < copyCount; ++i)
        {
            uint32_t newId = 0;
            uint32_t sourceId = 0;
            if (!readPod(m_fileData, copyCursor, newId) || !readPod(m_fileData, copyCursor, sourceId))
                return fail(error, "truncated WDC1 copy table in " + filename);

            auto const source = m_recordIndexById.find(sourceId);
            if (source == m_recordIndexById.end())
                return fail(error, "WDC1 copy table references unknown source record in " + filename);

            RecordRef copy = m_records[source->second];
            copy.id = newId;

            uint32_t const copyIndex = static_cast<uint32_t>(m_records.size());
            if (!m_recordIndexById.emplace(newId, copyIndex).second)
                return fail(error, "WDC1 copy table repeats a record id in " + filename);
            m_records.push_back(copy);
        }

        return true;
    }

    uint32_t WDC1File::getRecordId(uint32_t recordIndex) const noexcept
    {
        return recordIndex < m_records.size() ? m_records[recordIndex].id : 0U;
    }

    bool WDC1File::findRecordIndex(uint32_t recordId, uint32_t& recordIndex) const noexcept
    {
        auto const itr = m_recordIndexById.find(recordId);
        if (itr == m_recordIndexById.end())
            return false;

        recordIndex = itr->second;
        return true;
    }

    uint64_t WDC1File::readPacked(size_t recordOffset, uint32_t bitOffset, uint32_t bitWidth) const
    {
        if (bitWidth == 0 || bitWidth > 64)
            return 0;

        uint32_t const byteIndex = bitOffset / 8U;
        uint32_t const bitShift = bitOffset & 7U;

        // A shifted 64 bit value spans up to nine bytes. The end of the record bounds
        // the read, the bytes behind it count as zero.
        uint32_t const byteCount = (bitShift + bitWidth + 7U) / 8U;
        uint64_t low = 0;
        uint64_t high = 0;
        for (uint32_t i = 0; i < byteCount; ++i)
        {
            if (byteIndex + i >= m_header.recordSize)
                break;

            size_t const position = recordOffset + byteIndex + i;
            if (position >= m_fileData.size())
                break;

            uint64_t const byte = m_fileData[position];
            if (i < 8U)
                low |= byte << (8U * i);
            else
                high = byte;
        }

        uint64_t value = low >> bitShift;
        if (bitShift != 0)
            value |= high << (64U - bitShift);

        if (bitWidth < 64)
            value &= (uint64_t(1) << bitWidth) - 1U;
        return value;
    }

    bool WDC1File::readRaw(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex, uint64_t& raw) const
    {
        raw = 0;
        if (recordIndex >= m_records.size() || field >= m_columns.size())
            return false;

        RecordRef const& ref = m_records[recordIndex];
        ColumnMeta const& column = m_columns[field];

        switch (column.compression)
        {
            case WDC1CompressionType::None:
            {
                // the column was checked against the record size when the file was loaded
                uint64_t const elementEndBit = (static_cast<uint64_t>(arrayIndex) + 1U) * column.elementSize * 8U;
                if (column.elementSize == 0 || column.elementSize > sizeof(raw) || elementEndBit > column.bitSize)
                    return false;

                size_t const position = ref.offset + column.bitOffset / 8U + static_cast<size_t>(column.elementSize) * arrayIndex;
                if (position > m_fileData.size() || m_fileData.size() - position < column.elementSize)
                    return false;

                std::memcpy(&raw, m_fileData.data() + position, column.elementSize);
                return true;
            }
            case WDC1CompressionType::BitPacked:
            {
                if (arrayIndex != 0)
                    return false;

                raw = readPacked(ref.offset, column.bitOffset, column.bitSize);

                // bit 0 of the third value marks a signed column
                if ((column.value3 & 0x1U) != 0 && column.bitSize < 64)
                {
                    uint64_t const sign = uint64_t(1) << (column.bitSize - 1U);
                    raw = (raw ^ sign) - sign;
                }
                return true;
            }
            case WDC1CompressionType::CommonData:
            {
                if (arrayIndex != 0)
                    return false;

                // the first value is the default of the records that are not listed
                auto const found = m_commonValues[field].find(ref.dataId);
                raw = found != m_commonValues[field].end() ? found->second : column.value1;
                return true;
            }
            case WDC1CompressionType::Pallet:
            case WDC1CompressionType::PalletArray:
            {
                uint64_t valueIndex = readPacked(ref.offset, column.bitOffset, column.bitSize);
                if (column.compression == WDC1CompressionType::PalletArray)
                {
                    // the third value is the number of elements of one array
                    if (arrayIndex >= column.value3)
                        return false;
                    valueIndex = valueIndex * column.value3 + arrayIndex;
                }
                else if (arrayIndex != 0)
                    return false;

                if (valueIndex >= m_palletValues[field].size())
                    return false;

                raw = m_palletValues[field][static_cast<size_t>(valueIndex)];
                return true;
            }
        }

        return false;
    }

    template <typename T>
    T WDC1File::readValue(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const
    {
        static_assert(std::is_integral_v<T>);

        uint64_t raw = 0;
        if (!readRaw(recordIndex, field, arrayIndex, raw))
            return T{};

        T value{};
        std::memcpy(&value, &raw, std::min(sizeof(T), sizeof(raw)));
        return value;
    }

    uint8_t WDC1File::getUInt8(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const
    {
        return readValue<uint8_t>(recordIndex, field, arrayIndex);
    }

    int8_t WDC1File::getInt8(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const
    {
        return readValue<int8_t>(recordIndex, field, arrayIndex);
    }

    uint16_t WDC1File::getUInt16(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const
    {
        return readValue<uint16_t>(recordIndex, field, arrayIndex);
    }

    int16_t WDC1File::getInt16(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const
    {
        return readValue<int16_t>(recordIndex, field, arrayIndex);
    }

    uint32_t WDC1File::getUInt32(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const
    {
        return readValue<uint32_t>(recordIndex, field, arrayIndex);
    }

    int32_t WDC1File::getInt32(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const
    {
        return readValue<int32_t>(recordIndex, field, arrayIndex);
    }

    std::string_view WDC1File::getString(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const
    {
        // a string field holds the position of its text in the string table
        uint64_t raw = 0;
        if (!readRaw(recordIndex, field, arrayIndex, raw))
            return {};

        if (raw >= m_header.stringTableSize)
            return {};

        size_t const position = m_stringTableOffset + static_cast<size_t>(raw);
        size_t const tableEnd = m_stringTableOffset + m_header.stringTableSize;
        if (position >= tableEnd || tableEnd > m_fileData.size())
            return {};

        char const* begin = reinterpret_cast<char const*>(m_fileData.data() + position);
        void const* terminator = std::memchr(begin, '\0', tableEnd - position);
        if (!terminator)
            return {};

        char const* end = static_cast<char const*>(terminator);
        return std::string_view(begin, static_cast<size_t>(end - begin));
    }
}
