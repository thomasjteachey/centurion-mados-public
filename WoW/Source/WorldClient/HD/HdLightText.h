#pragma once

#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace HD {
    // One of our light text files, line by line. A realm whose data archive carries its own copy (forever_data\<name>, as
    // Eternity's does: its land has other lights than Centurion's on the same maps) is lit by that one; everybody else
    // reads the client's folder forever_data.
    class LightText {
    public:
        explicit LightText(const char* name) {
            const std::string path = std::string("forever_data\\") + name;
            void* data = nullptr;
            uint32_t size = 0;
            if (SFile::LoadFile(path.c_str(), &data, &size, 0, nullptr)) {
                m_text.assign(static_cast<const char*>(data), size);
                SFile::Unload(data);
                m_found = m_fromArchive = true;
                return;
            }
            FILE* file = std::fopen(path.c_str(), "rb");
            if (!file) file = std::fopen(("..\\..\\" + path).c_str(), "rb");
            if (!file) return;
            m_found = true;
            char part[65536];
            for (size_t n; (n = std::fread(part, 1, sizeof part, file)) != 0;) m_text.append(part, n);
            std::fclose(file);
        }

        bool Found() const { return m_found; }
        bool FromArchive() const { return m_fromArchive; }

        // As fgets: at most size - 1 characters, the line's end included.
        bool Line(char* line, size_t size) {
            if (m_at >= m_text.size()) return false;
            const size_t end = m_text.find('\n', m_at);
            const size_t rest = (end == std::string::npos ? m_text.size() : end + 1) - m_at;
            const size_t n = std::min(rest, size - 1);
            std::memcpy(line, m_text.data() + m_at, n);
            line[n] = '\0';
            m_at += n;
            return true;
        }

    private:
        std::string m_text;
        size_t m_at = 0;
        bool m_found = false;
        bool m_fromArchive = false;
    };
}
