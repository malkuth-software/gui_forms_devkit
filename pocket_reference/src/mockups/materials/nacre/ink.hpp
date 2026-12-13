#pragma once
#include "deck.hpp"
#include "print.hpp"
#include <filesystem>
#include <nacre/geometry.hpp>
namespace marsh {
struct PlateCache {
    std::vector<Color> ground, printed;
};
struct Ink final {
    std::array<PlateCache, 19> cache{};
    std::vector<Color> paper = std::vector<Color>(W * H);
    std::vector<Color> pixels = std::vector<Color>(W * H);
    std::vector<Color> grain = std::vector<Color>(W * H);
    std::array<CGImageRef, 6> art{};
    CGContextRef page = nullptr, frame = nullptr;
    int cached = -1;
    bool second = true;
    bool zoom = false;
    std::string filter;
    explicit Ink(const std::filesystem::path& dir);
    ~Ink();
    Ink(const Ink&) = delete;
    Ink& operator=(const Ink&) = delete;
    void prepare(const Controls& c, const Library& library);
    void overlay(const Controls& c, const nacre::Sheet& surface, const nacre::Changes& dirty);
    bool decorated = false;
    void text(CGContextRef ctx, const char* label, float x, float y, float size, int style = 0,
              bool center = false, Color color = 0x162c41);
};
} // namespace marsh
