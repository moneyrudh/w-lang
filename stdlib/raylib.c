// raylib.w's C helper: raylib's functions that take its structs (Color, Rectangle, Vector2),
// as functions that take numbers, which W's ext fun can call (DECISIONS.md, D7). wlang compiles
// this file with any program that uses raylib.
#include <raylib.h>

static Color color_of(int r, int g, int b, int a) {
    return (Color){ (unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)a };
}

void wrl_clear(int r, int g, int b, int a) {
    ClearBackground(color_of(r, g, b, a));
}

void wrl_rect(float x, float y, float width, float height, int r, int g, int b, int a) {
    DrawRectangleRec((Rectangle){ x, y, width, height }, color_of(r, g, b, a));
}

void wrl_circle(float x, float y, float radius, int r, int g, int b, int a) {
    DrawCircleV((Vector2){ x, y }, radius, color_of(r, g, b, a));
}

void wrl_line(float x1, float y1, float x2, float y2, float thickness, int r, int g, int b, int a) {
    DrawLineEx((Vector2){ x1, y1 }, (Vector2){ x2, y2 }, thickness, color_of(r, g, b, a));
}

void wrl_text(const char* text, int x, int y, int size, int r, int g, int b, int a) {
    DrawText(text, x, y, size, color_of(r, g, b, a));
}

void wrl_number(int n, int x, int y, int size, int r, int g, int b, int a) {
    DrawText(TextFormat("%d", n), x, y, size, color_of(r, g, b, a));
}
