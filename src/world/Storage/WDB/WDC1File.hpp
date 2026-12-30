/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace WDB
{
    /// How the values of a column are stored, as the file names it
    enum class WDC1CompressionType : uint32_t
    {
        None = 0,           // plain bytes inside the record
        BitPacked = 1,      // some bits inside the record
        CommonData = 2,     // a default value, the records that differ are listed by id
        Pallet = 3,         // some bits inside the record index a list of values
        PalletArray = 4     // some bits inside the record index a list of arrays
    };

    /// What a caller knows of a table before it is read. The hashes guard against
    /// a file of another table or of a client whose columns moved.
    struct WDC1TableSchema
    {
        char const* filename{nullptr};
        uint32_t tableHash{0};
        uint32_t layoutHash{0};
        uint32_t fieldCount{0};     // columns of the file, the id of a table with an id list is not one of them
    };

    /// Reader for the WDC1 client tables (7.3.x). It reads the tables whose records
    /// have a fixed size: a file with an offset map or with relationship data is refused.
    /// A file that is refused or broken leaves the reader empty.
    class WDC1File
    {
    public:
        bool load(std::string const& filename, WDC1TableSchema const& schema, std::string* error = nullptr);

        [[nodiscard]] uint32_t getRecordCount() const noexcept { return static_cast<uint32_t>(m_records.size()); }
        [[nodiscard]] uint32_t getFieldCount() const noexcept { return m_header.fieldCount; }
        [[nodiscard]] uint32_t getTableHash() const noexcept { return m_header.tableHash; }
        [[nodiscard]] uint32_t getLayoutHash() const noexcept { return m_header.layoutHash; }
        [[nodiscard]] uint32_t getMinId() const noexcept { return m_header.minId; }
        [[nodiscard]] uint32_t getMaxId() const noexcept { return m_header.maxId; }

        [[nodiscard]] uint32_t getRecordId(uint32_t recordIndex) const noexcept;
        [[nodiscard]] bool findRecordIndex(uint32_t recordId, uint32_t& recordIndex) const noexcept;

        [[nodiscard]] uint8_t getUInt8(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex = 0) const;
        [[nodiscard]] int8_t getInt8(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex = 0) const;
        [[nodiscard]] uint16_t getUInt16(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex = 0) const;
        [[nodiscard]] int16_t getInt16(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex = 0) const;
        [[nodiscard]] uint32_t getUInt32(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex = 0) const;
        [[nodiscard]] int32_t getInt32(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex = 0) const;
        [[nodiscard]] std::string_view getString(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex = 0) const;

    private:
        struct Header
        {
            uint32_t signature{0};
            uint32_t recordCount{0};
            uint32_t fieldCount{0};
            uint32_t recordSize{0};
            uint32_t stringTableSize{0};
            uint32_t tableHash{0};
            uint32_t layoutHash{0};
            uint32_t minId{0};
            uint32_t maxId{0};
            uint32_t locale{0};
            uint32_t copyTableSize{0};
            uint16_t flags{0};
            uint16_t indexField{0};
            uint32_t totalFieldCount{0};
            uint32_t packedDataOffset{0};
            uint32_t lookupColumnCount{0};
            uint32_t offsetMapOffset{0};
            uint32_t idListSize{0};
            uint32_t fieldStorageInfoSize{0};
            uint32_t commonDataSize{0};
            uint32_t palletDataSize{0};
            uint32_t relationshipDataSize{0};
        };

        struct ColumnMeta
        {
            uint16_t bitOffset{0};              // first bit of the column inside a record
            uint16_t bitSize{0};                // bits of the column inside a record, all elements of an array
            uint32_t additionalDataSize{0};     // bytes of the column in the pallet or common data
            WDC1CompressionType compression{WDC1CompressionType::None};
            uint32_t value1{0};
            uint32_t value2{0};
            uint32_t value3{0};
            uint32_t elementSize{0};            // bytes of one element of a plain column
        };

        struct RecordRef
        {
            size_t offset{0};       // position of the record in the file
            uint32_t id{0};
            uint32_t dataId{0};     // id of the record the bytes belong to, differs from the id for a copied record
        };

        bool parse(std::string const& filename, WDC1TableSchema const& schema, std::string* error);
        void reset();

        [[nodiscard]] bool readRaw(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex, uint64_t& raw) const;
        [[nodiscard]] uint64_t readPacked(size_t recordOffset, uint32_t bitOffset, uint32_t bitWidth) const;

        template <typename T>
        [[nodiscard]] T readValue(uint32_t recordIndex, uint32_t field, uint32_t arrayIndex) const;

        Header m_header{};
        std::vector<uint8_t> m_fileData;
        std::vector<ColumnMeta> m_columns;
        std::vector<std::vector<uint32_t>> m_palletValues;
        std::vector<std::unordered_map<uint32_t, uint32_t>> m_commonValues;
        std::vector<RecordRef> m_records;
        std::unordered_map<uint32_t, uint32_t> m_recordIndexById;
        size_t m_stringTableOffset{0};
    };
}
