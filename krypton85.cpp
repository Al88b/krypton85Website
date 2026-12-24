// krypton85.cpp
// 10 seconds of analogue TV static, then a C64-style screen "loading" from tape,
// then a photo cube that spins until you quit.
// SDL2 + legacy (fixed-function) OpenGL. No other dependencies.
// Needs photo.bmp next to the program (any square 24-bit BMP will do).
//
// Linux:   g++ -O2 -std=c++11 krypton85.cpp -o krypton85 $(sdl2-config --cflags --libs) -lGL
// macOS:   clang++ -O2 -std=c++11 krypton85.cpp -o krypton85 $(sdl2-config --cflags --libs) -framework OpenGL
// MinGW:   g++ -O2 -std=c++11 krypton85.cpp -o krypton85 -lmingw32 -lSDL2main -lSDL2 -lopengl32
//
// Keys:    Space = restart   F = fullscreen   M = mute   Esc = quit
//
// The tape is simulated once, one CPU cycle at a time. That single signal
// drives both the speaker and the border colour, so the stripes you see really
// are the sound you hear, painted by a PAL raster beam.

#include <SDL.h>
#include <SDL_opengl.h>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#ifndef GL_GENERATE_MIPMAP          // OpenGL 1.4; missing from some old headers
#define GL_GENERATE_MIPMAP 0x8191
#endif

// ---------------------------------------------------------------- settings
static const char*  MESSAGE        = "LOAD KRYPTON 85";  // A-Z, 0-9, space, . , " :
static const double STATIC_SECONDS = 10.0;
static const double TYPE_DELAY     = 0.6;    // pause before typing starts
static const double TYPE_INTERVAL  = 0.09;   // seconds per typed character
static const double TAPE_DELAY     = 0.8;    // pause between typing and tape
static const double LOAD_SECONDS   = 12.0;   // tape loading time before the cube
static const bool   TAPE_WITH_CUBE = false;  // true = stripes and noise never stop
static const char*  PHOTO_FILE     = "photo.bmp";
static const double SPIN_X_SECONDS = 12.0;   // time for one full turn on each axis
static const double SPIN_Y_SECONDS = 8.0;
static const float  VOLUME         = 0.20f;

// ---------------------------------------------------------------- PAL C64 timing
static const int    CYCLES_PER_LINE = 63;
static const int    LINES           = 312;
static const double CPU_HZ          = 985248.0;
static const double FRAME_SECONDS   = CYCLES_PER_LINE * LINES / CPU_HZ;  // ~1/50.12
static const int    AUDIO_HZ        = 44100;

// Visible picture: a 320x200 text area surrounded by border.
static const int W = 384, H = 272;
static const int SCR_X = 32, SCR_Y = 36, SCR_W = 320, SCR_H = 200;
static const int FIRST_LINE  = 20;   // raster line at the top of the picture
static const int FIRST_CYCLE = 8;    // beam cycle at the left edge (8 pixels per cycle)
static const int TEX = 512;          // power-of-two texture for old GL

static const uint8_t PALETTE[16][3] = {
    {0x00,0x00,0x00},{0xFF,0xFF,0xFF},{0x68,0x37,0x2B},{0x70,0xA4,0xB2},
    {0x6F,0x3D,0x86},{0x58,0x8D,0x43},{0x35,0x28,0x79},{0xB8,0xC7,0x6F},
    {0x6F,0x4F,0x25},{0x43,0x39,0x00},{0x9A,0x67,0x59},{0x44,0x44,0x44},
    {0x6C,0x6C,0x6C},{0x9A,0xD2,0x84},{0x6C,0x5E,0xB5},{0x95,0x95,0x95}
};
enum { BLACK = 0, BLUE = 6, LIGHT_BLUE = 14 };

// ---------------------------------------------------------------- 8x8 font
static const uint8_t LETTERS[26][8] = {
    {0x18,0x3C,0x66,0x7E,0x66,0x66,0x66,0}, {0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0},
    {0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0}, {0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0},
    {0x7E,0x60,0x60,0x78,0x60,0x60,0x7E,0}, {0x7E,0x60,0x60,0x78,0x60,0x60,0x60,0},
    {0x3C,0x66,0x60,0x6E,0x66,0x66,0x3C,0}, {0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0},
    {0x3C,0x18,0x18,0x18,0x18,0x18,0x3C,0}, {0x1E,0x0C,0x0C,0x0C,0x0C,0x6C,0x38,0},
    {0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0}, {0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0},
    {0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0}, {0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0},
    {0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0}, {0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0},
    {0x3C,0x66,0x66,0x66,0x66,0x3C,0x0E,0}, {0x7C,0x66,0x66,0x7C,0x78,0x6C,0x66,0},
    {0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0}, {0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0},
    {0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0}, {0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0},
    {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0}, {0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0},
    {0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0}, {0x7E,0x06,0x0C,0x18,0x30,0x60,0x7E,0}
};
static const uint8_t DIGITS[10][8] = {
    {0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0}, {0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0},
    {0x3C,0x66,0x06,0x0C,0x30,0x60,0x7E,0}, {0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0},
    {0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0}, {0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0},
    {0x3C,0x66,0x60,0x7C,0x66,0x66,0x3C,0}, {0x7E,0x66,0x0C,0x18,0x18,0x18,0x18,0},
    {0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0}, {0x3C,0x66,0x66,0x3E,0x06,0x66,0x3C,0}
};
static const uint8_t PERIOD[8] = {0,0,0,0,0,0x18,0x18,0};
static const uint8_t COMMA[8]  = {0,0,0,0,0,0x18,0x18,0x30};
static const uint8_t QUOTE[8]  = {0x66,0x66,0x66,0,0,0,0,0};
static const uint8_t COLON[8]  = {0,0x18,0x18,0,0x18,0x18,0,0};
static const uint8_t SPACE[8]  = {0,0,0,0,0,0,0,0};

static const uint8_t* glyph(char c) {
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return LETTERS[c - 'A'];
    if (c >= '0' && c <= '9') return DIGITS[c - '0'];
    if (c == '.') return PERIOD;
    if (c == ',') return COMMA;
    if (c == '"') return QUOTE;
    if (c == ':') return COLON;
    return SPACE;
}

// ---------------------------------------------------------------- random numbers
static uint32_t rngState = 0x1985C64u;
static inline uint32_t rnd() {
    rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
    return rngState;
}
static inline float rnd01() { return float(rnd() >> 8) * (1.0f / 16777216.0f); }
static inline float rndBi() { return rnd01() * 2.0f - 1.0f; }

// ---------------------------------------------------------------- tape signal
// Sections repeat: silence -> pilot tone (even stripes) -> data (ragged stripes).
struct Tape {
    enum Section { SILENCE, PILOT, DATA };
    Section section;
    double  sectionLeft;   // cycles left in this section
    double  untilEdge;     // cycles until the signal next flips
    int     level;         // -1, 0 or +1
    int     border;        // current border colour
    int     bitsLeft;
    int     byteRun;       // real programs contain runs of repeated bytes
    uint8_t byteValue, shifter;
    double  halfPulse;

    void reset() {
        section = SILENCE; sectionLeft = 0.2 * CPU_HZ;
        untilEdge = 0; level = 0; border = LIGHT_BLUE;
        bitsLeft = 0; byteRun = 0; byteValue = shifter = 0; halfPulse = 200;
    }

    void nextSection() {
        untilEdge = 0;
        switch (section) {
        case SILENCE: section = PILOT; sectionLeft = 2.5 * CPU_HZ; level = 1; break;
        case PILOT:   section = DATA;  sectionLeft = (6.0 + 5.0 * rnd01()) * CPU_HZ;
                      bitsLeft = 0; byteRun = 0; break;
        case DATA:    section = SILENCE; sectionLeft = 0.35 * CPU_HZ; level = 0; break;
        }
    }

    void nextBit() {
        if (bitsLeft == 0) {
            if (byteRun == 0) {
                bool repeated = rnd01() < 0.04f;
                byteRun   = repeated ? 30 + int(rnd() % 150) : 1;
                byteValue = repeated && (rnd() & 1) ? 0x00 : uint8_t(rnd() >> 11);
            }
            --byteRun;
            shifter = byteValue;
            bitsLeft = 8;
        }
        halfPulse = (shifter & 0x80) ? 262.0 : 138.0;   // long = 1, short = 0
        shifter = uint8_t(shifter << 1);
        --bitsLeft;
    }

    inline void tick() {
        if (--sectionLeft <= 0) nextSection();
        if (section == SILENCE) return;
        if (--untilEdge > 0) return;

        level = -level;
        if (section == PILOT) {
            halfPulse = 197.0;
            border = level > 0 ? LIGHT_BLUE : BLACK;
        } else {
            if (level > 0) nextBit();          // each bit is one high + one low half
            border = (border + 1) & 15;        // the classic INC $D020
        }
        untilEdge += halfPulse * (1.0 + 0.02 * rndBi());   // a little tape wobble
    }
};

// ---------------------------------------------------------------- program state
static uint8_t            pixels[W * H * 3];
static std::vector<float> audio;
static Tape   tape;
static double showTime;        // seconds since start or restart
static double sampleClock;     // fractional CPU cycles until the next audio sample
static float  lpA, lpB, dcIn, dcOut;
static float  humPos;

static void restart() {
    showTime = 0; sampleClock = 0;
    lpA = lpB = dcIn = dcOut = 0; humPos = 0;
    tape.reset();
}

static inline void put(int x, int y, const uint8_t* c) {
    uint8_t* p = pixels + (y * W + x) * 3;
    p[0] = c[0]; p[1] = c[1]; p[2] = c[2];
}

static inline uint8_t toByte(float v) {
    return uint8_t(v <= 0 ? 0 : v >= 1 ? 255 : v * 255.0f);
}

// ---------------------------------------------------------------- TV static
static void staticFrame() {
    humPos += 1.7f;                            // slow rolling mains-hum bar
    if (humPos >= H) humPos -= H;

    for (int y = 0; y < H; ++y) {
        float d = float(y) - humPos;
        if (d < 0) d += H;
        float hum  = d < 70 ? 0.10f * (1.0f - d / 70.0f) : 0.0f;
        float line = 0.05f * rndBi();          // each line's gain drifts slightly
        float v = 0, streak = 0;
        for (int x = 0; x < W; ++x) {
            // Limited receiver bandwidth smears the noise horizontally.
            v = v * 0.45f + rndBi() * 0.55f;
            if (rnd01() < 0.0012f) streak = rnd01() < 0.6f ? 0.8f : -0.6f;
            streak *= 0.86f;                   // impulse interference
            float l = 0.40f + v * 0.85f + streak + hum + line;
            uint8_t c[3] = { toByte(l * 0.96f), toByte(l * 0.98f), toByte(l * 1.04f) };
            put(x, y, c);
        }
    }
    // Hiss: white noise with the harshest top end rolled off.
    sampleClock += CYCLES_PER_LINE * LINES;
    const double step = CPU_HZ / AUDIO_HZ;
    while (sampleClock >= step) {
        sampleClock -= step;
        lpA += 0.55f * (rndBi() - lpA);
        audio.push_back(lpA * 0.8f * VOLUME);
    }
}

// ---------------------------------------------------------------- C64 screen
static int messageLength() {
    int len = 0;
    while (MESSAGE[len]) ++len;
    return len;
}

static double tapeStartTime() {                // seconds after the static ends
    return TYPE_DELAY + messageLength() * TYPE_INTERVAL + TAPE_DELAY;
}

// Seconds since the cube appeared; negative while it is still loading.
static double cubeTime() {
    return showTime - STATIC_SECONDS - tapeStartTime() - LOAD_SECONDS;
}

static void c64Frame(double t) {
    const int  len    = messageLength();
    const bool loaded = cubeTime() >= 0;
    const bool tapeOn = t >= tapeStartTime() && (!loaded || TAPE_WITH_CUBE);
    if (loaded && !tapeOn) tape.border = LIGHT_BLUE;
    const double step      = CPU_HZ / AUDIO_HZ;

    // Run one PAL frame. The beam paints 8 pixels per CPU cycle.
    for (int line = 0; line < LINES; ++line) {
        int y = line - FIRST_LINE;
        for (int cyc = 0; cyc < CYCLES_PER_LINE; ++cyc) {
            if (tapeOn) tape.tick();

            int x = (cyc - FIRST_CYCLE) * 8;
            if (y >= 0 && y < H && x >= 0 && x < W)
                for (int i = 0; i < 8; ++i) put(x + i, y, PALETTE[tape.border]);

            sampleClock += 1.0;
            if (sampleClock >= step) {
                sampleClock -= step;
                float in = tapeOn ? tape.level * 0.8f + rndBi() * 0.04f : 0.0f;
                lpA += 0.50f * (in  - lpA);    // tape and speaker roll-off
                lpB += 0.50f * (lpA - lpB);
                dcOut = lpB - dcIn + 0.995f * dcOut;
                dcIn = lpB;
                audio.push_back(dcOut * VOLUME);
            }
        }
    }

    // Blue rectangle.
    for (int y = 0; y < SCR_H; ++y)
        for (int x = 0; x < SCR_W; ++x)
            put(SCR_X + x, SCR_Y + y, PALETTE[BLUE]);

    if (loaded) return;                        // the cube takes over from the text

    // Typed text, wrapped at 40 columns, starting on the second row.
    int typed = t < TYPE_DELAY ? 0 : int((t - TYPE_DELAY) / TYPE_INTERVAL) + 1;
    if (typed > len) typed = len;
    for (int i = 0; i <= typed; ++i) {
        int col = i % 40, row = 1 + i / 40;
        if (row >= 25) break;
        bool cursor = (i == typed);
        if (cursor && (tapeOn || int(t * 3.0) % 2)) break;   // hidden while loading
        const uint8_t* g = glyph(cursor ? ' ' : MESSAGE[i]);
        for (int gy = 0; gy < 8; ++gy)
            for (int gx = 0; gx < 8; ++gx)
                if (cursor || (g[gy] & (0x80 >> gx)))
                    put(SCR_X + col * 8 + gx, SCR_Y + row * 8 + gy, PALETTE[LIGHT_BLUE]);
    }
}

static void advanceFrame() {
    if (showTime < STATIC_SECONDS) staticFrame();
    else                           c64Frame(showTime - STATIC_SECONDS);
    showTime += FRAME_SECONDS;
}

// ---------------------------------------------------------------- photo cube
static bool loadPhoto(GLuint tex) {
    SDL_Surface* bmp = NULL;
    if (char* base = SDL_GetBasePath()) {      // look beside the program first
        bmp = SDL_LoadBMP((std::string(base) + PHOTO_FILE).c_str());
        SDL_free(base);
    }
    if (!bmp) bmp = SDL_LoadBMP(PHOTO_FILE);   // then in the current folder
    if (!bmp) return false;
    SDL_Surface* rgba = SDL_ConvertSurfaceFormat(bmp, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(bmp);
    if (!rgba) return false;

    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, rgba->w, rgba->h, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
    SDL_FreeSurface(rgba);
    return true;
}

static void drawCube(GLuint photo, double t) {
    // Corners run top-left, bottom-left, bottom-right, top-right as seen from outside.
    static const float N[6][3] = {{0,0,1},{0,0,-1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}};
    static const float V[6][4][3] = {
        {{-1, 1, 1},{-1,-1, 1},{ 1,-1, 1},{ 1, 1, 1}},   // front
        {{ 1, 1,-1},{ 1,-1,-1},{-1,-1,-1},{-1, 1,-1}},   // back
        {{ 1, 1, 1},{ 1,-1, 1},{ 1,-1,-1},{ 1, 1,-1}},   // right
        {{-1, 1,-1},{-1,-1,-1},{-1,-1, 1},{-1, 1, 1}},   // left
        {{-1, 1,-1},{-1, 1, 1},{ 1, 1, 1},{ 1, 1,-1}},   // top
        {{-1,-1, 1},{-1,-1,-1},{ 1,-1,-1},{ 1,-1, 1}}    // bottom
    };
    static const float UV[4][2] = {{0,0},{0,1},{1,1},{1,0}};

    // Sized so that even a corner-on cube stays inside the blue rectangle.
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glFrustum(-0.5733, 0.5733, -0.43, 0.43, 1.0, 20.0);
    glMatrixMode(GL_MODELVIEW);  glLoadIdentity();

    const float lightPos[4] = {0.4f, 0.6f, 1.0f, 0.0f};   // fixed, over the shoulder
    const float ambient[4]  = {0.45f, 0.45f, 0.45f, 1.0f};
    const float white[4]    = {1, 1, 1, 1};
    glLightfv(GL_LIGHT0, GL_POSITION, lightPos);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, white);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glMaterialfv(GL_FRONT, GL_AMBIENT_AND_DIFFUSE, white);

    // fmod keeps the angles small, so it stays smooth however long it runs.
    glTranslatef(0, 0, -6);
    glRotatef(float(std::fmod(t, SPIN_X_SECONDS) / SPIN_X_SECONDS * 360.0), 1, 0, 0);
    glRotatef(float(std::fmod(t, SPIN_Y_SECONDS) / SPIN_Y_SECONDS * 360.0), 0, 1, 0);

    // A cube is convex, so hiding back faces is enough; no depth buffer needed.
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, photo);
    glBegin(GL_QUADS);
    for (int f = 0; f < 6; ++f) {
        glNormal3fv(N[f]);
        for (int i = 0; i < 4; ++i) { glTexCoord2fv(UV[i]); glVertex3fv(V[f][i]); }
    }
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
}

// ---------------------------------------------------------------- drawing
static void pictureProjection() {
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glOrtho(0, W, H, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);  glLoadIdentity();
}

static void draw(SDL_Window* win, GLuint tex, GLuint photo) {
    int ww, wh;
    SDL_GL_GetDrawableSize(win, &ww, &wh);
    glViewport(0, 0, ww, wh);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    int vw = ww, vh = ww * 3 / 4;              // keep a 4:3 picture
    if (vh > wh) { vh = wh; vw = wh * 4 / 3; }
    if (vw < 1 || vh < 1) return;
    glViewport((ww - vw) / 2, (wh - vh) / 2, vw, vh);

    pictureProjection();

    // The picture.
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGB, GL_UNSIGNED_BYTE, pixels);
    const float u = float(W) / TEX, v = float(H) / TEX;
    glColor3f(1, 1, 1);
    glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex2f(0, 0);
        glTexCoord2f(u, 0); glVertex2f(W, 0);
        glTexCoord2f(u, v); glVertex2f(W, H);
        glTexCoord2f(0, v); glVertex2f(0, H);
    glEnd();
    glDisable(GL_TEXTURE_2D);

    if (cubeTime() >= 0) {                     // under the scanlines, like the rest
        drawCube(photo, cubeTime());
        pictureProjection();
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Scanlines, only when there are enough pixels to avoid moire.
    if (vh >= H * 2) {
        glColor4f(0, 0, 0, 0.14f);
        glBegin(GL_QUADS);
        for (int y = 0; y < H; ++y) {
            glVertex2f(0, y + 0.5f); glVertex2f(W, y + 0.5f);
            glVertex2f(W, y + 1.0f); glVertex2f(0, y + 1.0f);
        }
        glEnd();
    }

    // Vignette: a fan that is clear in the middle and dark at the corners.
    const float cx = W * 0.5f, cy = H * 0.5f;
    const float ring[9][3] = {
        {0,0,.16f},{cx,0,.08f},{(float)W,0,.16f},{(float)W,cy,.08f},{(float)W,(float)H,.16f},
        {cx,(float)H,.08f},{0,(float)H,.16f},{0,cy,.08f},{0,0,.16f}
    };
    glBegin(GL_TRIANGLE_FAN);
    glColor4f(0, 0, 0, 0); glVertex2f(cx, cy);
    for (int i = 0; i < 9; ++i) { glColor4f(0, 0, 0, ring[i][2]); glVertex2f(ring[i][0], ring[i][1]); }
    glEnd();
}

static int fail(const char* what) {
    std::fprintf(stderr, "%s: %s\n", what, SDL_GetError());
    SDL_Quit();
    return 1;
}

int main(int, char**) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return fail("SDL_Init");

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    SDL_Window* win = SDL_CreateWindow("KRYPTON 85",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 720,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win) return fail("SDL_CreateWindow");
    SDL_GLContext gl = SDL_GL_CreateContext(win);
    if (!gl) return fail("SDL_GL_CreateContext");
    SDL_GL_SetSwapInterval(1);

    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    {
        std::vector<uint8_t> blank(TEX * TEX * 3, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, TEX, TEX, 0, GL_RGB, GL_UNSIGNED_BYTE, blank.data());
    }

    GLuint photo;
    glGenTextures(1, &photo);
    if (!loadPhoto(photo))
        std::fprintf(stderr, "Could not load %s, the cube will be plain: %s\n",
                     PHOTO_FILE, SDL_GetError());

    // Sound is optional: carry on silently if there is no audio device.
    SDL_AudioDeviceID dev = 0;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want;
        SDL_zero(want);
        want.freq = AUDIO_HZ; want.format = AUDIO_F32SYS; want.channels = 1; want.samples = 1024;
        dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    }
    if (dev) {
        std::vector<float> lead(AUDIO_HZ / 20, 0.0f);          // 50 ms cushion
        SDL_QueueAudio(dev, lead.data(), Uint32(lead.size() * sizeof(float)));
        SDL_PauseAudioDevice(dev, 0);
    } else {
        std::fprintf(stderr, "No audio: %s\n", SDL_GetError());
    }

    restart();
    bool running = true, muted = false;
    double owed = FRAME_SECONDS;
    Uint64 last = SDL_GetPerformanceCounter();
    const double freq = double(SDL_GetPerformanceFrequency());

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = false;
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                switch (e.key.keysym.sym) {
                case SDLK_ESCAPE: running = false; break;
                case SDLK_SPACE:  restart(); break;
                case SDLK_m:      muted = !muted; break;
                case SDLK_f:
                    SDL_SetWindowFullscreen(win,
                        (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP)
                            ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                    break;
                default: break;
                }
            }
        }

        // Fixed 50 Hz simulation, whatever the monitor's refresh rate.
        Uint64 now = SDL_GetPerformanceCounter();
        owed += double(now - last) / freq;
        last = now;
        if (owed > 0.25) owed = 0.25;                          // after a stall, don't race
        while (owed >= FRAME_SECONDS) {
            advanceFrame();
            owed -= FRAME_SECONDS;
        }

        if (dev && !audio.empty()) {
            if (muted) audio.assign(audio.size(), 0.0f);
            // Drop a chunk if the queue has drifted too far behind the picture.
            if (SDL_GetQueuedAudioSize(dev) < Uint32(AUDIO_HZ / 5 * sizeof(float)))
                SDL_QueueAudio(dev, audio.data(), Uint32(audio.size() * sizeof(float)));
        }
        audio.clear();

        draw(win, tex, photo);
        SDL_GL_SwapWindow(win);
        SDL_Delay(1);                                          // be kind if vsync is off
    }

    if (dev) SDL_CloseAudioDevice(dev);
    glDeleteTextures(1, &tex);
    glDeleteTextures(1, &photo);
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
