#pragma once
#include "ModContract.h"
#include "WidgetKit.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace HudGrip {
    constexpr int Size = 15;

    namespace Detail {
        inline void Big(std::vector<uint8_t>& Out, const uint32_t V) {
            for (int S = 24; S >= 0; S -= 8) Out.push_back(static_cast<uint8_t>(V >> S));
        }
        inline uint32_t Crc(const uint8_t* D, const size_t N) {
            uint32_t C = ~0u;
            for (size_t i = 0; i < N; i++) {
                C ^= D[i];
                for (int k = 0; k < 8; k++) C = C >> 1 ^ (0xEDB88320u & (0u - (C & 1)));
            }
            return ~C;
        }
        inline std::vector<uint8_t> Png(const int W, const int H, const std::vector<uint8_t>& Rgba) {
            std::vector<uint8_t> Raw;
            for (int Y = 0; Y < H; Y++) {
                Raw.push_back(0);
                Raw.insert(Raw.end(), Rgba.begin() + Y * W * 4, Rgba.begin() + (Y + 1) * W * 4);
            }
            std::vector<uint8_t> Z{0x78, 0x01, 1, static_cast<uint8_t>(Raw.size()), static_cast<uint8_t>(Raw.size() >> 8),
                                   static_cast<uint8_t>(~Raw.size()), static_cast<uint8_t>(~Raw.size() >> 8)};
            Z.insert(Z.end(), Raw.begin(), Raw.end());
            uint32_t A = 1, B = 0;
            for (const uint8_t Byte : Raw) {
                A = (A + Byte) % 65521;
                B = (B + A) % 65521;
            }
            Big(Z, B << 16 | A);
            std::vector<uint8_t> Out{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
            auto Chunk = [&](const char* Type, const std::vector<uint8_t>& Body) {
                Big(Out, static_cast<uint32_t>(Body.size()));
                const size_t Start = Out.size();
                Out.insert(Out.end(), Type, Type + 4);
                Out.insert(Out.end(), Body.begin(), Body.end());
                Big(Out, Crc(Out.data() + Start, Out.size() - Start));
            };
            std::vector<uint8_t> Head;
            Big(Head, W);
            Big(Head, H);
            Head.insert(Head.end(), {8, 6, 0, 0, 0});
            Chunk("IHDR", Head);
            Chunk("IDAT", Z);
            Chunk("IEND", {});
            return Out;
        }
    }

    inline WidgetKit::UiImage Image(const ModHost* Host) {
        static WidgetKit::UiImage Loaded;
        if (Loaded || !Host || !Host->LoadUiImage) return Loaded;
        std::vector<uint8_t> P(Size * Size * 4, 0);
        auto Blend = [&P](const int X, const int Y, const uint32_t Rgb, const float A) {
            if (X < 0 || Y < 0 || X >= Size || Y >= Size || A <= 0) return;
            uint8_t* D = &P[(Y * Size + X) * 4];
            const float Da = D[3] / 255.f, Oa = A + Da * (1 - A);
            for (int k = 0; k < 3; k++) {
                const float S = static_cast<float>(Rgb >> (16 - 8 * k) & 255);
                D[k] = static_cast<uint8_t>(std::lround((S * A + D[k] * Da * (1 - A)) / Oa));
            }
            D[3] = static_cast<uint8_t>(std::lround(Oa * 255));
        };
        for (int y = 0; y < Size; y++)
            for (int x = 0; x < Size; x++) {
                const float QX = std::abs(x + .5f - Size / 2.f) - (Size / 2.f - 3.f), QY = std::abs(y + .5f - Size / 2.f) - (Size / 2.f - 3.f);
                const float Dist = std::hypot(std::max(QX, 0.f), std::max(QY, 0.f)) + std::min(std::max(QX, QY), 0.f) - 3.f;
                Blend(x, y, 0x000000, std::clamp(.5f - Dist, 0.f, 1.f) * .85f);
                Blend(x, y, 0x3A3A3A, std::clamp(-.5f - Dist, 0.f, 1.f) * .9f);
            }
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) {
                const int X = 3 + c * 4, Y = 3 + r * 4;
                Blend(X, Y, 0xD8D8D8, 1.f);
            }
        const auto Png = Detail::Png(Size, Size, P);
        Loaded.Id = Host->LoadUiImage(Png.data(), static_cast<uint32_t>(Png.size()), &Loaded.Width, &Loaded.Height);
        return Loaded;
    }
}
