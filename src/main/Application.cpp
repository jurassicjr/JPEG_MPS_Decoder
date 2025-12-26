#include "Application.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "domain/entities/BitStream.h"


namespace Main {
    namespace {
        constexpr std::array<uint8_t, 64> zigzag_to_natural = {
            0,  1,  8,  16, 9,  2,  3,  10,
            17, 24, 32, 25, 18, 11, 4,  5,
            12, 19, 26, 33, 40, 48, 41, 34,
            27, 20, 13, 6,  7,  14, 21, 28,
            35, 42, 49, 56, 57, 50, 43, 36,
            29, 22, 15, 23, 30, 37, 44, 51,
            58, 59, 52, 45, 38, 31, 39, 46,
            53, 60, 61, 54, 47, 55, 62, 63
        };

        uint8_t clamp_to_u8(const int v) {
            if (v < 0) return 0;
            if (v > 255) return 255;
            return static_cast<uint8_t>(v);
        }

        std::array<uint8_t, 64> idct_8x8(const std::array<int32_t, 64> &coeffs) {
            static constexpr double inv_sqrt2 = 0.70710678118654752440;
            static constexpr double pi = 3.14159265358979323846;

            double tmp[8][8]{};
            for (int y = 0; y < 8; ++y) {
                for (int x = 0; x < 8; ++x) {
                    double sum = 0.0;
                    for (int u = 0; u < 8; ++u) {
                        const double cu = (u == 0) ? inv_sqrt2 : 1.0;
                        const double c = std::cos(((2.0 * x + 1.0) * u * pi) / 16.0);
                        sum += cu * static_cast<double>(coeffs[y * 8 + u]) * c;
                    }
                    tmp[y][x] = sum * 0.5;
                }
            }

            std::array<uint8_t, 64> out{};
            for (int x = 0; x < 8; ++x) {
                for (int y = 0; y < 8; ++y) {
                    double sum = 0.0;
                    for (int v = 0; v < 8; ++v) {
                        const double cv = (v == 0) ? inv_sqrt2 : 1.0;
                        const double c = std::cos(((2.0 * y + 1.0) * v * pi) / 16.0);
                        sum += cv * tmp[v][x] * c;
                    }
                    const int value = static_cast<int>(std::lround(sum * 0.5 + 128.0));
                    out[y * 8 + x] = clamp_to_u8(value);
                }
            }
            return out;
        }
    }

    std::map<unsigned short, std::string> marker_mapping = {
        {0xffd8, "Start of Image"},
        {0xffe0, "Application Default Header"},
        {0xffe1, "APP1"},
        {0xffe2, "APP2"},
        {0xffe3, "APP3"},
        {0xffe4, "APP4"},
        {0xffe5, "APP5"},
        {0xffe6, "APP6"},
        {0xffe7, "APP7"},
        {0xffe8, "APP8"},
        {0xffe9, "APP9"},
        {0xffea, "APP10"},
        {0xffeb, "APP11"},
        {0xffec, "APP12"},
        {0xffed, "APP13"},
        {0xffee, "APP15"},
        {0xffdb, "Quantization Table"},
        {0xffc0, "Start of Frame"},
        {0xffc2, "Start of Frame"},
        {0xffc4, "Define Huffman Table"},
        {0xffdd, "Define Restart Interval"},
        {0xffda, "Start of Scan"},
        {0xffd9, "End of Image"}
    };

    int Application::run(char *filePath) {
        try {
            load_image(&filePath[0]);
            return 0;
        } catch (const std::exception &e) {
            std::cerr << "Decoder error: " << e.what() << std::endl;
            return 1;
        }
    }

    uint16_t Application::read_u16_value(std::ifstream *ifs) {
        uint16_t value = 0;
        if (!ifs->read(reinterpret_cast<char *>(&value), sizeof(value))) {
            throw std::runtime_error("Failed to read u16" );
        }
        return std::byteswap(value);
    }

    uint16_t Application::read_segment_payload_length(std::ifstream *ifs) {
        const auto length_including_self = read_u16_value(ifs);
        if (length_including_self < 2) {
            throw std::runtime_error("Invalid JPEG segment length" );
        }
        return static_cast<uint16_t>(length_including_self - 2);
    }

    void Application::define_quantization_table(std::ifstream *ifs) {
        const uint16_t payload_len = read_segment_payload_length(ifs);
        std::vector<uint8_t> payload(payload_len);
        if (!ifs->read(reinterpret_cast<char *>(payload.data()), payload_len)) {
            throw std::runtime_error("Failed to read DQT payload");
        }

        size_t pos = 0;
        while (pos < payload.size()) {
            const auto table_info = payload[pos++];
            const auto precision = static_cast<uint8_t>(table_info >> 4 & 0x0F);
            const auto table_id = static_cast<uint8_t>(table_info & 0x0F);
            if (table_id > 3) {
                throw std::runtime_error("DQT: invalid table id");
            }

            std::array<uint16_t, 64> table{};
            if (precision == 0) {
                if (pos + 64 > payload.size()) {
                    throw std::runtime_error("DQT: truncated 8-bit table");
                }
                for (size_t i = 0; i < 64; ++i) {
                    table[zigzag_to_natural[i]] = payload[pos++];
                }
            } else if (precision == 1) {
                if (pos + 128 > payload.size()) {
                    throw std::runtime_error("DQT: truncated 16-bit table");
                }
                for (size_t i = 0; i < 64; ++i) {
                    const uint16_t v = static_cast<uint16_t>(payload[pos] << 8U) | payload[pos + 1];
                    pos += 2;
                    table[zigzag_to_natural[i]] = v;
                }
            } else {
                throw std::runtime_error("DQT: invalid precision");
            }

            quantization_tables_[table_id] = table;
        }
    }

    void Application::decode_huffman_table(std::ifstream *ifs) {
        const uint16_t payload_len = read_segment_payload_length(ifs);
        std::vector<uint8_t> dht(payload_len);
        if (!ifs->read(reinterpret_cast<char *>(dht.data()), payload_len)) {
            throw std::runtime_error("Failed to read DHT payload");
        }

        size_t counter = 0;
        while (counter < dht.size()) {
            if (counter + 1 + 16 > dht.size()) {
                throw std::runtime_error("DHT: truncated header");
            }
            const auto ht_information = dht[counter++];
            const auto table_class = static_cast<uint8_t>((ht_information >> 4) & 0x0F);
            const auto table_id = static_cast<uint8_t>(ht_information & 0x0F);

            unsigned int elements_count = 0;
            std::array<uint8_t, 16> lengths{};
            for (size_t i = 0; i < 16; ++i) {
                lengths[i] = dht[counter + i];
                elements_count += lengths[i];
            }
            counter += 16;
            if (counter + elements_count > dht.size()) {
                throw std::runtime_error("DHT: truncated symbols");
            }
            std::vector<uint8_t> symbols(elements_count);
            std::copy(dht.begin() + static_cast<long>(counter),
                      dht.begin() + static_cast<long>(counter + elements_count),
                      symbols.begin());
            counter += elements_count;

            auto *huffman_tree = new HuffmanTree(table_class, table_id, lengths);
            huffman_tree->set_symbols(symbols);
            huffman_tree->construct_huffman_tree();
            huffman_tables_.push_back(huffman_tree);
        }
    }

    void Application::decode_start_of_frame(std::ifstream *ifs, const uint16_t marker) {
        progressive_ = (marker == 0xffc2);
        if (progressive_) {
            throw std::runtime_error("Progressive JPEG (SOF2) is not supported");
        }

        const uint16_t payload_len = read_segment_payload_length(ifs);
        std::vector<uint8_t> sof(payload_len);
        if (!ifs->read(reinterpret_cast<char *>(sof.data()), payload_len)) {
            throw std::runtime_error("Failed to read SOF0 payload");
        }
        if (sof.size() < 6) {
            throw std::runtime_error("SOF0: payload too small");
        }

        precision_ = sof[0];
        height_ = static_cast<uint16_t>(sof[1] << 8U) | sof[2];
        width_ = static_cast<uint16_t>(sof[3] << 8U) | sof[4];
        num_components_ = sof[5];
        if (precision_ != 8) {
            throw std::runtime_error("Only 8-bit precision JPEG is supported");
        }
        if (num_components_ != 1 && num_components_ != 3) {
            throw std::runtime_error("Unsupported number of components");
        }

        frame_components_.clear();
        frame_components_.reserve(num_components_);
        max_horizontal_sampling_ = 1;
        max_vertical_sampling_ = 1;

        size_t counter = 6;
        for (uint8_t i = 0; i < num_components_; ++i) {
            if (counter + 3 > sof.size()) {
                throw std::runtime_error("SOF0: truncated component specification");
            }
            FrameComponent c;
            c.id = sof[counter++];
            const auto sampling = sof[counter++];
            c.horizontal_sampling = static_cast<uint8_t>((sampling >> 4) & 0x0F);
            c.vertical_sampling = static_cast<uint8_t>(sampling & 0x0F);
            c.quantization_table_id = sof[counter++];

            max_horizontal_sampling_ = std::max(max_horizontal_sampling_, c.horizontal_sampling);
            max_vertical_sampling_ = std::max(max_vertical_sampling_, c.vertical_sampling);

            frame_components_.push_back(c);
        }
    }

    void Application::decode_start_of_scan(std::ifstream *ifs) {
        const uint16_t sos_header_len = read_segment_payload_length(ifs);

        std::vector<uint8_t> sos_header(sos_header_len);
        if (!ifs->read(reinterpret_cast<char *>(sos_header.data()), sos_header_len)) {
            throw std::runtime_error("Failed to read SOS header payload.");
        }

        if (sos_header.size() < 2) {
            throw std::runtime_error("SOS: header too small");
        }

        const auto scan_components = sos_header[0];
        size_t pos = 1;
        for (uint8_t i = 0; i < scan_components; ++i) {
            if (pos + 2 > sos_header.size()) {
                throw std::runtime_error("SOS: truncated component selectors");
            }
            const auto component_id = sos_header[pos++];
            const auto table_selectors = sos_header[pos++];
            const auto dc_id = static_cast<uint8_t>((table_selectors >> 4) & 0x0F);
            const auto ac_id = static_cast<uint8_t>(table_selectors & 0x0F);

            auto *component = find_frame_component(component_id);
            if (component == nullptr) {
                throw std::runtime_error("SOS: unknown component id");
            }
            component->dc_huffman_table_id = dc_id;
            component->ac_huffman_table_id = ac_id;
        }

        // Skip Ss, Se, Ah/Al (baseline expects 0,63,0).
        if (pos + 3 > sos_header.size()) {
            throw std::runtime_error("SOS: missing spectral selection");
        }
        const auto ss = sos_header[pos++];
        const auto se = sos_header[pos++];
        const auto ahal = sos_header[pos++];
        if (ss != 0 || se != 63 || ahal != 0) {
            throw std::runtime_error("Only baseline sequential SOS is supported");
        }

        //    In entropy-coded data:
        //      - 0xFF 0x00 means literal data byte 0xFF (byte-stuffing).
        //      - 0xFF D0..D7 are restart markers (can appear inside scan).
        //      - 0xFF <nonzero, not restart> is a real marker => scan ends.
        std::vector<uint8_t> sos_entropy;
        sos_entropy.reserve(64 * 1024);

        while (true) {
            uint8_t current = 0;
            if (!ifs->read(reinterpret_cast<char *>(&current), 1)) {
                throw std::runtime_error("Unexpected EOF while reading entropy-coded scan data.");
            }
            if (current != 0xFF) {
                sos_entropy.push_back(current);
                continue;
            }
            uint8_t next = 0;
            if (!ifs->read(reinterpret_cast<char *>(&next), 1)) {
                throw std::runtime_error("Unexpected EOF after 0xFF in entropy-coded scan data.");
            }

            while (next == 0xFF) {
                if (!ifs->read(reinterpret_cast<char *>(&next), 1)) {
                    throw std::runtime_error("Unexpected EOF while skipping 0xFF fill bytes.");
                }
            }

            if (next == 0x00) {
                sos_entropy.push_back(0xFF);
                continue;
            }

            if (next >= 0xD0 && next <= 0xD7) {
                sos_entropy.push_back(0xFF);
                sos_entropy.push_back(next);
                continue;
            }

            ifs->seekg(-2, std::ios::cur);
            if (!*ifs) {
                throw std::runtime_error("Failed to seek back to marker boundary.");
            }
            break;
        }
        auto bit_stream = std::make_unique<BitStream>(sos_entropy);

        const auto mcu_width = static_cast<uint16_t>(max_horizontal_sampling_ * 8);
        const auto mcu_height = static_cast<uint16_t>(max_vertical_sampling_ * 8);
        const auto mcu_cols = static_cast<uint16_t>((width_ + mcu_width - 1) / mcu_width);
        const auto mcu_rows = static_cast<uint16_t>((height_ + mcu_height - 1) / mcu_height);

        std::vector previous_dc(frame_components_.size(), 0);
        uint8_t expected_restart_marker = 0;

        std::vector<uint8_t> output;
        const bool grayscale = (num_components_ == 1);
        output.resize(static_cast<size_t>(width_) * height_ * (grayscale ? 1U : 3U));

        const auto index_for_component_id = [&](const uint8_t component_id) -> std::optional<size_t> {
            for (size_t i = 0; i < frame_components_.size(); ++i) {
                if (frame_components_[i].id == component_id) {
                    return i;
                }
            }
            return std::nullopt;
        };

        const auto y_index = index_for_component_id(1).value_or(0);
        const auto cb_index = index_for_component_id(2).value_or(1);
        const auto cr_index = index_for_component_id(3).value_or(2);
        if (!grayscale && (y_index >= frame_components_.size() || cb_index >= frame_components_.size() || cr_index >= frame_components_.size())) {
            throw std::runtime_error("Could not map Y/Cb/Cr components");
        }

        const auto total_mcus = static_cast<size_t>(mcu_rows) * mcu_cols;
        size_t decoded_mcus = 0;

        for (uint16_t my = 0; my < mcu_rows; ++my) {
            for (uint16_t mx = 0; mx < mcu_cols; ++mx) {
                struct ComponentBuffer {
                    const FrameComponent *component{};
                    uint16_t width{};
                    uint16_t height{};
                    std::vector<uint8_t> samples;
                };

                std::vector<ComponentBuffer> buffers;
                buffers.reserve(frame_components_.size());

                for (const auto &comp: frame_components_) {
                    ComponentBuffer b;
                    b.component = &comp;
                    b.width = static_cast<uint16_t>(comp.horizontal_sampling * 8);
                    b.height = static_cast<uint16_t>(comp.vertical_sampling * 8);
                    b.samples.resize(static_cast<size_t>(b.width) * b.height);
                    buffers.push_back(std::move(b));
                }

                for (size_t ci = 0; ci < frame_components_.size(); ++ci) {
                    const auto &comp = frame_components_[ci];
                    auto &buf = buffers[ci];

                    const auto *dc_table = find_huffman_table(0, comp.dc_huffman_table_id);
                    const auto *ac_table = find_huffman_table(1, comp.ac_huffman_table_id);
                    if (dc_table == nullptr || ac_table == nullptr) {
                        throw std::runtime_error("Missing Huffman table for component");
                    }
                    if (comp.quantization_table_id > 3 || !quantization_tables_[comp.quantization_table_id].has_value()) {
                        throw std::runtime_error("Missing quantization table for component");
                    }
                    const auto &qtable = quantization_tables_[comp.quantization_table_id].value();

                    for (uint8_t by = 0; by < comp.vertical_sampling; ++by) {
                        for (uint8_t bx = 0; bx < comp.horizontal_sampling; ++bx) {
                            std::array<int32_t, 64> coeffs{};
                            coeffs.fill(0);

                            const auto dc_size = dc_table->decode_symbol(*bit_stream);
                            const auto dc_diff = receive_extend(*bit_stream, dc_size);
                            const auto dc = previous_dc[ci] + dc_diff;
                            previous_dc[ci] = dc;

                            std::array<int16_t, 64> zz{};
                            zz.fill(0);
                            zz[0] = static_cast<int16_t>(dc);

                            int k = 1;
                            while (k < 64) {
                                const auto rs = ac_table->decode_symbol(*bit_stream);
                                if (rs == 0x00) {
                                    break;
                                }
                                const auto run = static_cast<uint8_t>((rs >> 4) & 0x0F);
                                const auto size = static_cast<uint8_t>(rs & 0x0F);

                                if (rs == 0xF0) {
                                    k += 16;
                                    continue;
                                }

                                k += run;
                                if (k >= 64) {
                                    throw std::runtime_error("AC decode overflow");
                                }
                                const auto ac = receive_extend(*bit_stream, size);
                                zz[k] = ac;
                                ++k;
                            }

                            for (int i = 0; i < 64; ++i) {
                                const auto idx = zigzag_to_natural[i];
                                coeffs[idx] = static_cast<int32_t>(zz[i]) * static_cast<int32_t>(qtable[idx]);
                            }

                            const auto block = idct_8x8(coeffs);
                            for (uint8_t y = 0; y < 8; ++y) {
                                for (uint8_t x = 0; x < 8; ++x) {
                                    const auto dst_x = static_cast<uint16_t>(bx * 8 + x);
                                    const auto dst_y = static_cast<uint16_t>(by * 8 + y);
                                    buf.samples[static_cast<size_t>(dst_y) * buf.width + dst_x] = block[y * 8 + x];
                                }
                            }
                        }
                    }
                }

                const uint16_t mcu_origin_x = mx * mcu_width;
                const uint16_t mcu_origin_y = my * mcu_height;

                const auto sample_component = [&](const ComponentBuffer &b, const uint16_t x, const uint16_t y) -> uint8_t {
                    const auto sx = static_cast<uint16_t>((static_cast<uint32_t>(x) * b.width) / mcu_width);
                    const auto sy = static_cast<uint16_t>((static_cast<uint32_t>(y) * b.height) / mcu_height);
                    return b.samples[static_cast<size_t>(sy) * b.width + sx];
                };

                for (uint16_t y = 0; y < mcu_height; ++y) {
                    const auto py = static_cast<uint16_t>(mcu_origin_y + y);
                    if (py >= height_) break;
                    for (uint16_t x = 0; x < mcu_width; ++x) {
                        const auto px = static_cast<uint16_t>(mcu_origin_x + x);
                        if (px >= width_) break;

                        if (grayscale) {
                            const auto yv = sample_component(buffers[0], x, y);
                            output[static_cast<size_t>(py) * width_ + px] = yv;
                            continue;
                        }

                        const auto yv = sample_component(buffers[y_index], x, y);
                        const auto cb = sample_component(buffers[cb_index], x, y);
                        const auto cr = sample_component(buffers[cr_index], x, y);

                        const auto yy = static_cast<double>(yv);
                        const double cb_s = static_cast<double>(cb) - 128.0;
                        const double cr_s = static_cast<double>(cr) - 128.0;

                        const int r = static_cast<int>(std::lround(yy + 1.402 * cr_s));
                        const int g = static_cast<int>(std::lround(yy - 0.344136 * cb_s - 0.714136 * cr_s));
                        const int b = static_cast<int>(std::lround(yy + 1.772 * cb_s));

                        const auto out_index = (static_cast<size_t>(py) * width_ + px) * 3U;
                        output[out_index + 0] = clamp_to_u8(r);
                        output[out_index + 1] = clamp_to_u8(g);
                        output[out_index + 2] = clamp_to_u8(b);
                    }
                }

                ++decoded_mcus;
                if (restart_interval_ != 0 && (decoded_mcus % restart_interval_) == 0 && decoded_mcus < total_mcus) {
                    bit_stream->align_to_byte();
                    const auto ff = bit_stream->get_byte();
                    const auto rst = bit_stream->get_byte();
                    if (ff != 0xFF || rst < 0xD0 || rst > 0xD7) {
                        throw std::runtime_error("Expected restart marker (RSTn) after restart interval");
                    }
                    const auto rst_index = static_cast<uint8_t>(rst - 0xD0);
                    if (rst_index != expected_restart_marker) {
                        // Some encoders may not strictly follow sequence checks; keep decoding but resync expectation.
                        expected_restart_marker = rst_index;
                    }
                    expected_restart_marker = static_cast<uint8_t>((expected_restart_marker + 1) & 0x07);
                    std::fill(previous_dc.begin(), previous_dc.end(), 0);
                }
            }
        }

        if (input_file_path_.empty()) {
            throw std::runtime_error("Missing input file path for output");
        }
        std::filesystem::path out_path = std::filesystem::path(input_file_path_);
        out_path.replace_extension(grayscale ? ".pgm" : ".ppm");

        std::ofstream ofs{out_path, std::ios::binary};
        if (!ofs) {
            throw std::runtime_error("Failed to open output file");
        }

        if (grayscale) {
            ofs << "P5\n" << width_ << " " << height_ << "\n255\n";
        } else {
            ofs << "P6\n" << width_ << " " << height_ << "\n255\n";
        }
        ofs.write(reinterpret_cast<const char *>(output.data()), static_cast<std::streamsize>(output.size()));
        ofs.flush();
        std::cout << "Wrote decoded image to: " << out_path.string() << std::endl;
    }

    const HuffmanTree *Application::find_huffman_table(const uint8_t table_class, const uint8_t table_id) const {
        for (const auto *t: huffman_tables_) {
            if (t != nullptr && t->get_table_class() == table_class && t->get_table_id() == table_id) {
                return t;
            }
        }
        return nullptr;
    }

    Application::FrameComponent *Application::find_frame_component(const uint8_t component_id) {
        for (auto &c: frame_components_) {
            if (c.id == component_id) {
                return &c;
            }
        }
        return nullptr;
    }

    const Application::FrameComponent *Application::find_frame_component(const uint8_t component_id) const {
        for (const auto &c: frame_components_) {
            if (c.id == component_id) {
                return &c;
            }
        }
        return nullptr;
    }

    int16_t Application::receive_extend(BitStream &bit_stream, const uint8_t size) {
        if (size == 0) return 0;
        const auto v = static_cast<int32_t>(bit_stream.get_bits(size));
        const auto vt = static_cast<int32_t>(1U << (size - 1U));
        if (v >= vt) {
            return static_cast<int16_t>(v);
        }
        return static_cast<int16_t>(v - ((1U << size) - 1U));
    }



    void Application::load_image(char *filePath) {
        input_file_path_ = filePath;
        std::cout << filePath << std::endl;
        if (std::ifstream ifs{filePath, std::ios::binary}) {
            ifs.seekg(0);
            unsigned short marker = 0xffd8;
            while (marker != 0xffd9) {
                ifs.read(reinterpret_cast<char *>(&marker), sizeof(marker));
                marker = std::byteswap(marker);
                unsigned short chunk_length;
                switch (marker) {
                    case 0xffd8:
                        std::cout << marker_mapping[marker] << std::endl;
                        break;
                    case 0xffe0:
                    case 0xffe1:
                    case 0xffe2:
                    case 0xffe3:
                    case 0xffe4:
                    case 0xffe5:
                    case 0xffe6:
                    case 0xffe7:
                    case 0xffe8:
                    case 0xffe9:
                    case 0xffea:
                    case 0xffeb:
                    case 0xffec:
                    case 0xffed:
                    case 0xffee:
                    case 0xffef:
                        std::cout << marker_mapping[marker] << std::endl;
                        chunk_length = read_segment_payload_length(&ifs);
                        ifs.seekg(chunk_length, std::ios::cur);
                        break;
                    case 0xffdb:
                        std::cout << marker_mapping[marker] << std::endl;
                        define_quantization_table(&ifs);
                        break;
                    case 0xffc0:
                    case 0xffc2:
                        std::cout << marker_mapping[marker] << std::endl;
                        decode_start_of_frame(&ifs, marker);
                        break;
                    case 0xffc4:
                        std::cout << marker_mapping[marker] << std::endl;
                        decode_huffman_table(&ifs);
                        break;
                    case 0xffdd: {
                        std::cout << marker_mapping[marker] << std::endl;
                        if (const auto payload_len = read_segment_payload_length(&ifs); payload_len != 2) {
                            ifs.seekg(payload_len, std::ios::cur);
                            break;
                        }
                        restart_interval_ = read_u16_value(&ifs);
                        break;
                    }
                    case 0xffda:
                        std::cout << marker_mapping[marker] << std::endl;
                        decode_start_of_scan(&ifs);
                    default:
                        break;
                }
            }
        }
    }
}
