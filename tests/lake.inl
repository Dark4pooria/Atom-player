// The lake of the mockup as a pretend film. Comes after glass_scene.inl.

struct Stop { float at; uint32_t color; };

uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t result = 0;
    for (const int shift : {0, 8, 16}) result |= static_cast<uint32_t>(std::lround(part(a, shift) + (part(b, shift) - part(a, shift)) * std::clamp(t, 0.0f, 1.0f))) << shift;
    return result;
}

uint32_t along(std::initializer_list<Stop> stops, float at) {
    const Stop* before = stops.begin();
    for (const Stop& stop : stops) {
        if (at < stop.at) return mix(before->color, stop.color, (at - before->at) / (stop.at - before->at));
        before = &stop;
    }
    return before->color;
}

bool inside(std::initializer_list<Point> corners, float x, float y) {
    bool in = false;
    const Point* b = corners.end() - 1;
    for (const Point& a : corners) {
        if ((a.y > y) != (b->y > y) && x < (b->x - a.x) * (y - a.y) / (b->y - a.y) + a.x) in = !in;
        b = &a;
    }
    return in;
}

uint32_t lake(float x, float y) {                 // 680 x 410
    uint32_t color = along({{0, 0x35364A}, {.45f, 0x735A6B}, {.85f, 0xE29565}, {1, 0xF3AE6C}}, y / 265);
    const float dx = x / 680 - .6f, dy = y / 265 - .95f;
    color = mix(0xFFC877, color, std::sqrt(dx * dx + dy * dy) / .6f);
    if (y >= 262) color = along({{0, 0xC08C68}, {.5f, 0x6D5460}, {1, 0x262639}}, (y - 262) / 148);
    if (inside({{50, 262}, {110, 240}, {160, 226}, {215, 232}, {250, 214}, {300, 205}, {330, 210}, {365, 176}, {400, 196}, {430, 188}, {455, 180}, {490, 208}, {530, 214}, {575, 232}, {630, 262}}, x, y)) color = 0x6B5876;
    if (inside({{50, 262}, {110, 280}, {160, 291}, {215, 286}, {250, 300}, {300, 308}, {330, 304}, {365, 331}, {400, 315}, {430, 321}, {455, 328}, {490, 305}, {530, 300}, {575, 286}, {630, 262}}, x, y)) color = mix(color, 0x54465F, .8f);
    if (inside({{0, 204}, {40, 226}, {72, 246}, {112, 262}, {72, 274}, {40, 290}, {0, 308}}, x, y)) color = 0x37324A;
    if (inside({{430, 262}, {500, 255}, {560, 240}, {612, 224}, {650, 236}, {680, 230}, {680, 292}, {650, 288}, {612, 294}, {560, 281}, {500, 268}}, x, y)) color = 0x1F1D2E;
    return color;
}

Film::Pixels lakeOf(int w, int h) {
    const float scale = std::max(w / 680.0f, h / 410.0f);
    return [=](int x, int y) { return lake((x + .5f - w / 2.0f) / scale + 340, (y + .5f - h / 2.0f) / scale + 205); };
}
