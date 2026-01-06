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

#ifdef _OPENMP
#include <omp.h>
#endif

#include "domain/entities/BitStream.h"


namespace Main {
    namespace {
        constexpr std::array<uint8_t, 64> zigzag_to_natural = {
            0, 1, 8, 16, 9, 2, 3, 10,
            17, 24, 32, 25, 18, 11, 4, 5,
            12, 19, 26, 33, 40, 48, 41, 34,
            27, 20, 13, 6, 7, 14, 21, 28,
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

    int Application::run(char *filePath, bool parallel_mode) {
        try {
            const auto start = std::chrono::high_resolution_clock::now();
            load_image(&filePath[0], parallel_mode);
            const auto end = std::chrono::high_resolution_clock::now();
            std::chrono::duration<double> elapsed_seconds = end - start;
            std::cout << "Elapsed time: " << elapsed_seconds.count() << " seconds." << std::endl;
            return 0;
        } catch (const std::exception &e) {
            std::cerr << "Decoder error: " << e.what() << std::endl;
            return 1;
        }
    }

    uint16_t Application::read_u16_value(std::ifstream *ifs) {
        uint16_t value = 0;
        if (!ifs->read(reinterpret_cast<char *>(&value), sizeof(value))) {
            throw std::runtime_error("Failed to read u16");
        }
        return std::byteswap(value);
    }

    uint16_t Application::read_segment_payload_length(std::ifstream *ifs) {
        const auto length_including_self = read_u16_value(ifs);
        if (length_including_self < 2) {
            throw std::runtime_error("Invalid JPEG segment length");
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
                    const uint16_t value = static_cast<uint16_t>(payload[pos] << 8U) | payload[pos + 1];
                    pos += 2;
                    table[zigzag_to_natural[i]] = value;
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
            const auto table_class = static_cast<uint8_t>(ht_information >> 4 & 0x0F);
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
            FrameComponent frame_component;
            frame_component.id = sof[counter++];
            const auto sampling = sof[counter++];
            frame_component.horizontal_sampling = static_cast<uint8_t>(sampling >> 4 & 0x0F);
            frame_component.vertical_sampling = static_cast<uint8_t>(sampling & 0x0F);
            frame_component.quantization_table_id = sof[counter++];

            max_horizontal_sampling_ = std::max(max_horizontal_sampling_, frame_component.horizontal_sampling);
            max_vertical_sampling_ = std::max(max_vertical_sampling_, frame_component.vertical_sampling);

            frame_components_.push_back(frame_component);
        }
    }

    static std::vector<uint8_t> extract_sos_entropy(std::ifstream *ifs, const std::vector<uint8_t> &sos_header,
                                                    size_t &pos) {
        if (pos + 3 > sos_header.size()) {
            throw std::runtime_error("SOS: missing spectral selection");
        }
        const auto start_of_spectral = sos_header[pos++];
        const auto spectral_end = sos_header[pos++];
        const auto ahal = sos_header[pos++]; // Successive Approximation bit high and low
        if (start_of_spectral != 0 || spectral_end != 63 || ahal != 0) {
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
        return sos_entropy;
    }

    std::array<int16_t, 256> Application::generate_color_conversion_tables(
        const bool grayscale, std::array<int16_t, 256> &cb_to_b_delta,
        std::array<int16_t, 256 * 256> &cbcr_to_g_delta) {
        std::array<int16_t, 256> cr_to_r_delta{};
        cb_to_b_delta = {};
        cbcr_to_g_delta = {};
        if (!grayscale) {
            for (int cr = 0; cr < 256; ++cr) {
                const double cr_s = static_cast<double>(cr) - 128.0;
                cr_to_r_delta[static_cast<size_t>(cr)] = static_cast<int16_t>(std::lround(1.402 * cr_s));
            }
            for (int cb = 0; cb < 256; ++cb) {
                const double cb_s = static_cast<double>(cb) - 128.0;
                cb_to_b_delta[static_cast<size_t>(cb)] = static_cast<int16_t>(std::lround(1.772 * cb_s));
                for (int cr = 0; cr < 256; ++cr) {
                    const double cr_s = static_cast<double>(cr) - 128.0;
                    const auto idx = static_cast<size_t>(cb) * 256U + static_cast<size_t>(cr);
                    cbcr_to_g_delta[idx] = static_cast<int16_t>(std::lround(-0.344136 * cb_s - 0.714136 * cr_s));
                }
            }
        }
        return cr_to_r_delta;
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
            const auto dc_id = static_cast<uint8_t>(table_selectors >> 4 & 0x0F);
            const auto ac_id = static_cast<uint8_t>(table_selectors & 0x0F);

            auto *component = find_frame_component(component_id);
            if (component == nullptr) {
                throw std::runtime_error("SOS: unknown component id");
            }
            component->dc_huffman_table_id = dc_id;
            component->ac_huffman_table_id = ac_id;
        }

        // Skip Ss, Se, Ah/Al (baseline expects 0,63,0).
        std::vector<uint8_t> sos_entropy = extract_sos_entropy(ifs, sos_header, pos);
        auto bit_stream = std::make_unique<BitStream>(sos_entropy);

        const auto mcu_width = static_cast<uint16_t>(max_horizontal_sampling_ * 8);
        const auto mcu_height = static_cast<uint16_t>(max_vertical_sampling_ * 8);
        const auto mcu_cols = static_cast<uint16_t>((width_ + mcu_width - 1) / mcu_width);
        const auto mcu_rows = static_cast<uint16_t>((height_ + mcu_height - 1) / mcu_height);

        std::vector previous_dc(frame_components_.size(), 0);
        uint8_t expected_restart_marker = 0;

        std::vector<uint8_t> output;
        const bool grayscale = num_components_ == 1;
        output.resize(static_cast<size_t>(width_) * height_ * (grayscale ? 1U : 3U));

        std::array<int16_t, 256> cb_to_b_delta{};
        std::array<int16_t, 256 * 256> cbcr_to_g_delta{};
        std::array<int16_t, 256> cr_to_r_delta = generate_color_conversion_tables(
            grayscale, cb_to_b_delta, cbcr_to_g_delta);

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
        if (!grayscale && (y_index >= frame_components_.size() || cb_index >= frame_components_.size() || cr_index >=
                           frame_components_.size())) {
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
                    ComponentBuffer component_buffer;
                    component_buffer.component = &comp;
                    component_buffer.width = static_cast<uint16_t>(comp.horizontal_sampling * 8);
                    component_buffer.height = static_cast<uint16_t>(comp.vertical_sampling * 8);
                    component_buffer.samples.resize(
                        static_cast<size_t>(component_buffer.width) * component_buffer.height);
                    buffers.push_back(std::move(component_buffer));
                }

                for (size_t component_index = 0; component_index < frame_components_.size(); ++component_index) {
                    const auto &comp = frame_components_[component_index];
                    auto &buf = buffers[component_index];

                    const auto *dc_table = find_huffman_table(0, comp.dc_huffman_table_id);
                    const auto *ac_table = find_huffman_table(1, comp.ac_huffman_table_id);
                    if (dc_table == nullptr || ac_table == nullptr) {
                        throw std::runtime_error("Missing Huffman table for component");
                    }
                    if (comp.quantization_table_id > 3 || !quantization_tables_[comp.quantization_table_id].
                        has_value()) {
                        throw std::runtime_error("Missing quantization table for component");
                    }
                    const auto &qtable = quantization_tables_[comp.quantization_table_id].value();

                    for (uint8_t by = 0; by < comp.vertical_sampling; ++by) {
                        for (uint8_t bx = 0; bx < comp.horizontal_sampling; ++bx) {
                            std::array<int32_t, 64> coeffs{};
                            coeffs.fill(0);

                            const auto dc_size = dc_table->decode_symbol(*bit_stream);
                            const auto dc_diff = receive_extend(*bit_stream, dc_size);
                            const auto dc = previous_dc[component_index] + dc_diff;
                            previous_dc[component_index] = dc;

                            std::array<int16_t, 64> quantized_values{};
                            quantized_values.fill(0);
                            quantized_values[0] = static_cast<int16_t>(dc);

                            int zigzag_idx = 1;
                            while (zigzag_idx < 64) {
                                const auto run_length_symbol = ac_table->decode_symbol(*bit_stream);
                                if (run_length_symbol == 0x00) {
                                    break;
                                }
                                const auto run = static_cast<uint8_t>(run_length_symbol >> 4 & 0x0F);
                                const auto size = static_cast<uint8_t>(run_length_symbol & 0x0F);

                                if (run_length_symbol == 0xF0) {
                                    zigzag_idx += 16;
                                    continue;
                                }

                                zigzag_idx += run;
                                if (zigzag_idx >= 64) {
                                    throw std::runtime_error("AC decode overflow");
                                }
                                const auto ac = receive_extend(*bit_stream, size);
                                quantized_values[zigzag_idx] = ac;
                                ++zigzag_idx;
                            }

                            for (int i = 0; i < 64; ++i) {
                                const auto idx = zigzag_to_natural[i];
                                coeffs[idx] = static_cast<int32_t>(quantized_values[i]) * static_cast<int32_t>(qtable[
                                                  idx]);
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

                const auto remaining_x = (mcu_origin_x < width_) ? (static_cast<uint32_t>(width_) - mcu_origin_x) : 0U;
                const auto remaining_y = (mcu_origin_y < height_)
                                             ? (static_cast<uint32_t>(height_) - mcu_origin_y)
                                             : 0U;
                const auto x_end = static_cast<uint16_t>(std::min<uint32_t>(mcu_width, remaining_x));
                const auto y_end = static_cast<uint16_t>(std::min<uint32_t>(mcu_height, remaining_y));

                const auto build_x_map = [&](const uint16_t component_width) {
                    std::vector<uint16_t> map_x(mcu_width);
                    for (uint16_t x = 0; x < mcu_width; ++x) {
                        map_x[x] = static_cast<uint16_t>((static_cast<uint32_t>(x) * component_width) / mcu_width);
                    }
                    return map_x;
                };

                const auto build_y_map = [&](const uint16_t component_height) {
                    std::vector<uint16_t> map_y(mcu_height);
                    for (uint16_t y = 0; y < mcu_height; ++y) {
                        map_y[y] = static_cast<uint16_t>((static_cast<uint32_t>(y) * component_height) / mcu_height);
                    }
                    return map_y;
                };

                const auto build_row_offsets = [&](const uint16_t component_width, const std::vector<uint16_t> &map_y) {
                    std::vector<size_t> row_offsets(mcu_height);
                    for (uint16_t y = 0; y < mcu_height; ++y) {
                        row_offsets[y] = static_cast<size_t>(map_y[y]) * component_width;
                    }
                    return row_offsets;
                };

                auto *const out = output.data();

                if (grayscale) {
                    const auto &y_buf = buffers[0];
                    const auto y_map_x = build_x_map(y_buf.width);
                    const auto y_map_y = build_y_map(y_buf.height);
                    const auto y_row_offsets = build_row_offsets(y_buf.width, y_map_y);
                    const auto *const y_samples = y_buf.samples.data();

                    for (uint16_t y = 0; y < y_end; ++y) {
                        const auto py = static_cast<uint16_t>(mcu_origin_y + y);
                        const auto out_row_base = static_cast<size_t>(py) * width_ + mcu_origin_x;
                        const auto y_row = y_row_offsets[y];
                        for (uint16_t x = 0; x < x_end; ++x) {
                            const auto yv = y_samples[y_row + static_cast<size_t>(y_map_x[x])];
                            out[out_row_base + x] = yv;
                        }
                    }
                } else {
                    const auto &y_buf = buffers[y_index];
                    const auto &cb_buf = buffers[cb_index];
                    const auto &cr_buf = buffers[cr_index];

                    const auto y_map_x = build_x_map(y_buf.width);
                    const auto y_map_y = build_y_map(y_buf.height);
                    const auto y_row_offsets = build_row_offsets(y_buf.width, y_map_y);

                    const auto cb_map_x = build_x_map(cb_buf.width);
                    const auto cb_map_y = build_y_map(cb_buf.height);
                    const auto cb_row_offsets = build_row_offsets(cb_buf.width, cb_map_y);

                    const auto cr_map_x = build_x_map(cr_buf.width);
                    const auto cr_map_y = build_y_map(cr_buf.height);
                    const auto cr_row_offsets = build_row_offsets(cr_buf.width, cr_map_y);

                    const auto *const y_samples = y_buf.samples.data();
                    const auto *const cb_samples = cb_buf.samples.data();
                    const auto *const cr_samples = cr_buf.samples.data();

                    for (uint16_t y = 0; y < y_end; ++y) {
                        const auto py = static_cast<uint16_t>(mcu_origin_y + y);
                        const auto out_row_base = (static_cast<size_t>(py) * width_ + mcu_origin_x) * 3U;

                        const auto y_row = y_row_offsets[y];
                        const auto cb_row = cb_row_offsets[y];
                        const auto cr_row = cr_row_offsets[y];

                        for (uint16_t x = 0; x < x_end; ++x) {
                            const uint8_t yv = y_samples[y_row + static_cast<size_t>(y_map_x[x])];
                            const uint8_t cb = cb_samples[cb_row + static_cast<size_t>(cb_map_x[x])];
                            const uint8_t cr = cr_samples[cr_row + static_cast<size_t>(cr_map_x[x])];

                            const int yy = static_cast<int>(yv);
                            const int r = yy + cr_to_r_delta[static_cast<size_t>(cr)];
                            const int g = yy + cbcr_to_g_delta[
                                              static_cast<size_t>(cb) * 256U + static_cast<size_t>(cr)];
                            const int b = yy + cb_to_b_delta[static_cast<size_t>(cb)];

                            const auto out_index = out_row_base + static_cast<size_t>(x) * 3U;
                            out[out_index + 0] = clamp_to_u8(r);
                            out[out_index + 1] = clamp_to_u8(g);
                            out[out_index + 2] = clamp_to_u8(b);
                        }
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
                    if (const auto rst_index = static_cast<uint8_t>(rst - 0xD0); rst_index != expected_restart_marker) {
                        // Some encoders may not strictly follow sequence checks; keep decoding but resync expectation. should be test
                        expected_restart_marker = rst_index;
                    }
                    expected_restart_marker = static_cast<uint8_t>((expected_restart_marker + 1) & 0x07);
                    std::ranges::fill(previous_dc, 0);
                }
            }
        }

        if (input_file_path_.empty()) {
            throw std::runtime_error("Missing input file path for output");
        }
        auto out_path = std::filesystem::path(input_file_path_);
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

    void Application::decode_start_of_scan_parallel(std::ifstream *ifs) {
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
            const auto dc_id = static_cast<uint8_t>(table_selectors >> 4 & 0x0F);
            const auto ac_id = static_cast<uint8_t>(table_selectors & 0x0F);

            auto *component = find_frame_component(component_id);
            if (component == nullptr) {
                throw std::runtime_error("SOS: unknown component id");
            }
            component->dc_huffman_table_id = dc_id;
            component->ac_huffman_table_id = ac_id;
        }

        std::vector<uint8_t> sos_entropy = extract_sos_entropy(ifs, sos_header, pos);
        auto bit_stream = std::make_unique<BitStream>(sos_entropy);

        const auto mcu_width = static_cast<uint16_t>(max_horizontal_sampling_ * 8);
        const auto mcu_height = static_cast<uint16_t>(max_vertical_sampling_ * 8);
        const auto mcu_cols = static_cast<uint16_t>((width_ + mcu_width - 1) / mcu_width);
        const auto mcu_rows = static_cast<uint16_t>((height_ + mcu_height - 1) / mcu_height);

        std::vector previous_dc(frame_components_.size(), 0);
        uint8_t expected_restart_marker = 0;

        const bool grayscale = num_components_ == 1;

        std::array<int16_t, 256> cb_to_b_delta{};
        std::array<int16_t, 256 * 256> cbcr_to_g_delta{};
        std::array<int16_t, 256> cr_to_r_delta = generate_color_conversion_tables(
            grayscale, cb_to_b_delta, cbcr_to_g_delta);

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
        if (!grayscale && (y_index >= frame_components_.size() || cb_index >= frame_components_.size() || cr_index >=
                           frame_components_.size())) {
            throw std::runtime_error("Could not map Y/Cb/Cr components");
        }

        const auto total_mcus = static_cast<size_t>(mcu_rows) * mcu_cols;
        size_t decoded_mcus = 0;

        // Structure to hold decoded coefficient blocks
        struct DecodedBlock {
            std::array<int32_t, 64> coeffs;
            uint8_t component_index;
            uint8_t bx, by;  // Block position within MCU
            uint16_t mx, my; // MCU position
        };

        std::vector<DecodedBlock> all_blocks;
        all_blocks.reserve(total_mcus * frame_components_.size() * 4); // Rough estimate

        // Phase 1: Sequential Huffman decoding (must be sequential due to bitstream)
        for (uint16_t my = 0; my < mcu_rows; ++my) {
            for (uint16_t mx = 0; mx < mcu_cols; ++mx) {
                for (size_t component_index = 0; component_index < frame_components_.size(); ++component_index) {
                    const auto &comp = frame_components_[component_index];

                    const auto *dc_table = find_huffman_table(0, comp.dc_huffman_table_id);
                    const auto *ac_table = find_huffman_table(1, comp.ac_huffman_table_id);
                    if (dc_table == nullptr || ac_table == nullptr) {
                        throw std::runtime_error("Missing Huffman table for component");
                    }
                    if (comp.quantization_table_id > 3 || !quantization_tables_[comp.quantization_table_id].
                        has_value()) {
                        throw std::runtime_error("Missing quantization table for component");
                    }
                    const auto &qtable = quantization_tables_[comp.quantization_table_id].value();

                    for (uint8_t by = 0; by < comp.vertical_sampling; ++by) {
                        for (uint8_t bx = 0; bx < comp.horizontal_sampling; ++bx) {
                            const auto dc_size = dc_table->decode_symbol(*bit_stream);
                            const auto dc_diff = receive_extend(*bit_stream, dc_size);
                            const auto dc = previous_dc[component_index] + dc_diff;
                            previous_dc[component_index] = dc;

                            std::array<int16_t, 64> quantized_values{};
                            quantized_values.fill(0);
                            quantized_values[0] = static_cast<int16_t>(dc);

                            int zigzag_idx = 1;
                            while (zigzag_idx < 64) {
                                const auto run_length_symbol = ac_table->decode_symbol(*bit_stream);
                                if (run_length_symbol == 0x00) {
                                    break;
                                }
                                const auto run = static_cast<uint8_t>(run_length_symbol >> 4 & 0x0F);
                                const auto size = static_cast<uint8_t>(run_length_symbol & 0x0F);

                                if (run_length_symbol == 0xF0) {
                                    zigzag_idx += 16;
                                    continue;
                                }

                                zigzag_idx += run;
                                if (zigzag_idx >= 64) {
                                    throw std::runtime_error("AC decode overflow");
                                }
                                const auto ac = receive_extend(*bit_stream, size);
                                quantized_values[zigzag_idx] = ac;
                                ++zigzag_idx;
                            }

                            // Dequantize and store
                            DecodedBlock block;
                            block.component_index = static_cast<uint8_t>(component_index);
                            block.bx = bx;
                            block.by = by;
                            block.mx = mx;
                            block.my = my;

                            for (int i = 0; i < 64; ++i) {
                                const auto idx = zigzag_to_natural[i];
                                block.coeffs[idx] = static_cast<int32_t>(quantized_values[i]) * static_cast<int32_t>(
                                                        qtable[idx]);
                            }

                            all_blocks.push_back(block);
                        }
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
                    if (const auto rst_index = static_cast<uint8_t>(rst - 0xD0); rst_index != expected_restart_marker) {
                        expected_restart_marker = rst_index;
                    }
                    expected_restart_marker = static_cast<uint8_t>((expected_restart_marker + 1) & 0x07);
                    std::ranges::fill(previous_dc, 0);
                }
            }
        }

        // Phase 2: Parallel IDCT computation
        std::vector<std::array<uint8_t, 64>> spatial_blocks(all_blocks.size());

#ifdef _OPENMP
        #pragma omp parallel for schedule(dynamic)
#endif
        for (size_t i = 0; i < all_blocks.size(); ++i) {
            spatial_blocks[i] = idct_8x8(all_blocks[i].coeffs);
        }

        // Phase 3: Reassemble into component buffers and convert to RGB (parallelized per MCU)
        std::vector<uint8_t> output;
        output.resize(static_cast<size_t>(width_) * height_ * (grayscale ? 1U : 3U));

        // Group blocks by MCU for reassembly
        struct MCUBlocks {
            uint16_t mx, my;
            std::vector<size_t> block_indices;
        };

        std::map<std::pair<uint16_t, uint16_t>, MCUBlocks> mcu_map;
        for (size_t i = 0; i < all_blocks.size(); ++i) {
            auto key = std::make_pair(all_blocks[i].mx, all_blocks[i].my);
            mcu_map[key].mx = all_blocks[i].mx;
            mcu_map[key].my = all_blocks[i].my;
            mcu_map[key].block_indices.push_back(i);
        }

        std::vector<MCUBlocks> mcus;
        mcus.reserve(mcu_map.size());
        for (auto &[key, mcu]: mcu_map) {
            mcus.push_back(std::move(mcu));
        }

#ifdef _OPENMP
        #pragma omp parallel for schedule(dynamic)
#endif
        for (size_t mcu_idx = 0; mcu_idx < mcus.size(); ++mcu_idx) {
            const auto &mcu = mcus[mcu_idx];
            const uint16_t mx = mcu.mx;
            const uint16_t my = mcu.my;

            // Reconstruct component buffers for this MCU
            struct ComponentBuffer {
                uint8_t component_index{};
                uint16_t width{};
                uint16_t height{};
                std::vector<uint8_t> samples;
            };

            std::vector<ComponentBuffer> buffers(frame_components_.size());
            for (size_t ci = 0; ci < frame_components_.size(); ++ci) {
                const auto &comp = frame_components_[ci];
                buffers[ci].component_index = static_cast<uint8_t>(ci);
                buffers[ci].width = static_cast<uint16_t>(comp.horizontal_sampling * 8);
                buffers[ci].height = static_cast<uint16_t>(comp.vertical_sampling * 8);
                buffers[ci].samples.resize(static_cast<size_t>(buffers[ci].width) * buffers[ci].height);
            }

            // Fill component buffers from spatial blocks
            for (const auto block_idx: mcu.block_indices) {
                const auto &block = all_blocks[block_idx];
                const auto &spatial = spatial_blocks[block_idx];
                auto &buf = buffers[block.component_index];

                for (uint8_t y = 0; y < 8; ++y) {
                    for (uint8_t x = 0; x < 8; ++x) {
                        const auto dst_x = static_cast<uint16_t>(block.bx * 8 + x);
                        const auto dst_y = static_cast<uint16_t>(block.by * 8 + y);
                        buf.samples[static_cast<size_t>(dst_y) * buf.width + dst_x] = spatial[y * 8 + x];
                    }
                }
            }

            // Convert to RGB/grayscale and write to output
            const uint16_t mcu_origin_x = mx * mcu_width;
            const uint16_t mcu_origin_y = my * mcu_height;

            const auto remaining_x = (mcu_origin_x < width_) ? (static_cast<uint32_t>(width_) - mcu_origin_x) : 0U;
            const auto remaining_y = (mcu_origin_y < height_) ? (static_cast<uint32_t>(height_) - mcu_origin_y) : 0U;
            const auto x_end = static_cast<uint16_t>(std::min<uint32_t>(mcu_width, remaining_x));
            const auto y_end = static_cast<uint16_t>(std::min<uint32_t>(mcu_height, remaining_y));

            const auto build_x_map = [&](const uint16_t component_width) {
                std::vector<uint16_t> map_x(mcu_width);
                for (uint16_t x = 0; x < mcu_width; ++x) {
                    map_x[x] = static_cast<uint16_t>((static_cast<uint32_t>(x) * component_width) / mcu_width);
                }
                return map_x;
            };

            const auto build_y_map = [&](const uint16_t component_height) {
                std::vector<uint16_t> map_y(mcu_height);
                for (uint16_t y = 0; y < mcu_height; ++y) {
                    map_y[y] = static_cast<uint16_t>((static_cast<uint32_t>(y) * component_height) / mcu_height);
                }
                return map_y;
            };

            const auto build_row_offsets = [&](const uint16_t component_width, const std::vector<uint16_t> &map_y) {
                std::vector<size_t> row_offsets(mcu_height);
                for (uint16_t y = 0; y < mcu_height; ++y) {
                    row_offsets[y] = static_cast<size_t>(map_y[y]) * component_width;
                }
                return row_offsets;
            };

            auto *const out = output.data();

            if (grayscale) {
                const auto &y_buf = buffers[0];
                const auto y_map_x = build_x_map(y_buf.width);
                const auto y_map_y = build_y_map(y_buf.height);
                const auto y_row_offsets = build_row_offsets(y_buf.width, y_map_y);
                const auto *const y_samples = y_buf.samples.data();

                for (uint16_t y = 0; y < y_end; ++y) {
                    const auto py = static_cast<uint16_t>(mcu_origin_y + y);
                    const auto out_row_base = static_cast<size_t>(py) * width_ + mcu_origin_x;
                    const auto y_row = y_row_offsets[y];
                    for (uint16_t x = 0; x < x_end; ++x) {
                        const auto yv = y_samples[y_row + static_cast<size_t>(y_map_x[x])];
                        out[out_row_base + x] = yv;
                    }
                }
            } else {
                const auto &y_buf = buffers[y_index];
                const auto &cb_buf = buffers[cb_index];
                const auto &cr_buf = buffers[cr_index];

                const auto y_map_x = build_x_map(y_buf.width);
                const auto y_map_y = build_y_map(y_buf.height);
                const auto y_row_offsets = build_row_offsets(y_buf.width, y_map_y);

                const auto cb_map_x = build_x_map(cb_buf.width);
                const auto cb_map_y = build_y_map(cb_buf.height);
                const auto cb_row_offsets = build_row_offsets(cb_buf.width, cb_map_y);

                const auto cr_map_x = build_x_map(cr_buf.width);
                const auto cr_map_y = build_y_map(cr_buf.height);
                const auto cr_row_offsets = build_row_offsets(cr_buf.width, cr_map_y);

                const auto *const y_samples = y_buf.samples.data();
                const auto *const cb_samples = cb_buf.samples.data();
                const auto *const cr_samples = cr_buf.samples.data();

                for (uint16_t y = 0; y < y_end; ++y) {
                    const auto py = static_cast<uint16_t>(mcu_origin_y + y);
                    const auto out_row_base = (static_cast<size_t>(py) * width_ + mcu_origin_x) * 3U;

                    const auto y_row = y_row_offsets[y];
                    const auto cb_row = cb_row_offsets[y];
                    const auto cr_row = cr_row_offsets[y];

                    for (uint16_t x = 0; x < x_end; ++x) {
                        const uint8_t yv = y_samples[y_row + static_cast<size_t>(y_map_x[x])];
                        const uint8_t cb = cb_samples[cb_row + static_cast<size_t>(cb_map_x[x])];
                        const uint8_t cr = cr_samples[cr_row + static_cast<size_t>(cr_map_x[x])];

                        const int yy = static_cast<int>(yv);
                        const int r = yy + cr_to_r_delta[static_cast<size_t>(cr)];
                        const int g = yy + cbcr_to_g_delta[static_cast<size_t>(cb) * 256U + static_cast<size_t>(cr)];
                        const int b = yy + cb_to_b_delta[static_cast<size_t>(cb)];

                        const auto out_index = out_row_base + static_cast<size_t>(x) * 3U;
                        out[out_index + 0] = clamp_to_u8(r);
                        out[out_index + 1] = clamp_to_u8(g);
                        out[out_index + 2] = clamp_to_u8(b);
                    }
                }
            }
        }

        // Write output file
        if (input_file_path_.empty()) {
            throw std::runtime_error("Missing input file path for output");
        }
        auto out_path = std::filesystem::path(input_file_path_);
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
        for (const auto *huffman_tree: huffman_tables_) {
            if (huffman_tree != nullptr && huffman_tree->get_table_class() == table_class && huffman_tree->
                get_table_id() == table_id) {
                return huffman_tree;
            }
        }
        return nullptr;
    }

    Application::FrameComponent *Application::find_frame_component(const uint8_t component_id) {
        for (auto &frame_component: frame_components_) {
            if (frame_component.id == component_id) {
                return &frame_component;
            }
        }
        return nullptr;
    }

    int16_t Application::receive_extend(BitStream &bit_stream, const uint8_t size) {
        if (size == 0) return 0;
        const auto extracted_bits = static_cast<int32_t>(bit_stream.get_bits(size));
        if (const auto value_threshold = static_cast<int32_t>(1U << (size - 1U)); extracted_bits >= value_threshold) {
            return static_cast<int16_t>(extracted_bits);
        }
        return static_cast<int16_t>(extracted_bits - ((1U << size) - 1U));
    }


    void Application::load_image(char *filePath, bool parallel_mode) {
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
                        if (parallel_mode) {
                            decode_start_of_scan_parallel(&ifs);
                        } else {
                            decode_start_of_scan(&ifs);
                        }
                    default:
                        break;
                }
            }
        }
    }
}
