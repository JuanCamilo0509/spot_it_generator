#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---------- Ajustes visuales ---------- */
#define BORDER_FRAC  0.035f   /* grosor del borde café (fracción del tamaño de la carta) */
#define GAP          1.0f     /* separación entre íconos (fracción de su diámetro)        */
#define SIZE_MIN     0.3f     /* peso mínimo aleatorio de cada ícono (fracción del máximo) */
#define FILL_TOTAL   0.55f    /* fracción del área del círculo que ocupan los íconos      */

static const uint8_t COL_BORDER[3] = {201, 145, 71};   /* café */
static const uint8_t COL_BG[3]     = {255, 255, 255}; /* blanco */

typedef struct {
    int w, h;
    uint8_t *rgba;
} Icon;

typedef struct {
    Icon *items;
    int cap;
} IconBank;

typedef struct {
    float x, y;   /* centro del slot en el círculo */
} Spot;

int *generar_spot_it(int n, int *out_cartas, int *out_por_carta) {
    if (n < 1) return NULL;
    int k = n + 1;
    int total = n * n + n + 1;
    int *deck = malloc((size_t)total * (size_t)k * sizeof(int));
    if (!deck) return NULL;

    int c = 0;
    for (int s = 0; s < k; s++) deck[c * k + s] = s;
    c++;

    for (int j = 0; j < n; j++) {
        deck[c * k + 0] = 0;
        for (int x = 0; x < n; x++) deck[c * k + 1 + x] = k + j * n + x;
        c++;
    }

    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            deck[c * k + 0] = i + 1;
            for (int x = 0; x < n; x++) {
                int y = (i * x + j) % n;
                deck[c * k + 1 + x] = k + x * n + y;
            }
            c++;
        }
    }

    *out_cartas = total;
    *out_por_carta = k;
    return deck;
}

static uint32_t xorshift32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static float rand_range(uint32_t *state, float lo, float hi) {
    float t = (float)(xorshift32(state) & 0x00FFFFFFu) / (float)0x01000000u;
    return lo + t * (hi - lo);
}

static int load_pam_rgba(const char *path, Icon *out) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "No se pudo abrir %s\n", path);
        return 0;
    }

    char line[256];
    if (!fgets(line, sizeof(line), f) || strncmp(line, "P7", 2) != 0) {
        fprintf(stderr, "%s: no es un PAM P7\n", path);
        fclose(f);
        return 0;
    }

    int w = 0, h = 0, depth = 0, maxval = 0;
    int seen_endhdr = 0;

    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (strncmp(line, "ENDHDR", 6) == 0) {
            seen_endhdr = 1;
            break;
        }
        if (sscanf(line, "WIDTH %d", &w) == 1) continue;
        if (sscanf(line, "HEIGHT %d", &h) == 1) continue;
        if (sscanf(line, "DEPTH %d", &depth) == 1) continue;
        if (sscanf(line, "MAXVAL %d", &maxval) == 1) continue;
    }

    if (!seen_endhdr || w <= 0 || h <= 0 || (depth != 3 && depth != 4) || maxval != 255) {
        fprintf(stderr, "%s: cabecera PAM no soportada (w=%d h=%d depth=%d maxval=%d)\n",
                path, w, h, depth, maxval);
        fclose(f);
        return 0;
    }

    size_t npx = (size_t)w * (size_t)h;
    size_t in_bytes = npx * (size_t)depth;
    uint8_t *in = malloc(in_bytes);
    if (!in || fread(in, 1, in_bytes, f) != in_bytes) {
        fprintf(stderr, "%s: datos incompletos\n", path);
        free(in);
        fclose(f);
        return 0;
    }
    fclose(f);

    uint8_t *buf = malloc(npx * 4);
    if (!buf) {
        free(in);
        return 0;
    }
    for (size_t i = 0; i < npx; i++) {
        const uint8_t *src = in + i * (size_t)depth;
        uint8_t *dst = buf + i * 4;
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = (depth == 4) ? src[3] : 255;
    }
    free(in);

    out->w = w;
    out->h = h;
    out->rgba = buf;
    return 1;
}

static int write_pam_rgba(const char *path, int w, int h, const uint8_t *rgba) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;

    fprintf(f,
            "P7\n"
            "WIDTH %d\n"
            "HEIGHT %d\n"
            "DEPTH 4\n"
            "MAXVAL 255\n"
            "TUPLTYPE RGB_ALPHA\n"
            "ENDHDR\n",
            w, h);

    size_t bytes = (size_t)w * (size_t)h * 4;
    int ok = fwrite(rgba, 1, bytes, f) == bytes;
    fclose(f);
    return ok;
}

static void bank_ensure(IconBank *bank, int idx) {
    if (idx < bank->cap) return;
    int new_cap = bank->cap ? bank->cap * 2 : 64;
    while (new_cap <= idx) new_cap *= 2;
    Icon *grown = realloc(bank->items, (size_t)new_cap * sizeof(Icon));
    if (!grown) return;
    memset(grown + bank->cap, 0, (size_t)(new_cap - bank->cap) * sizeof(Icon));
    bank->items = grown;
    bank->cap = new_cap;
}

static void load_icons(const char *dir_path, IconBank *bank) {
    DIR *dir = opendir(dir_path);
    if (!dir) {
        fprintf(stderr, "No se pudo abrir el directorio '%s'\n", dir_path);
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        const char *name = ent->d_name;
        if (name[0] != 'i') continue;

        char *end = NULL;
        long idx = strtol(name + 1, &end, 10);
        if (end == name + 1 || *end != '_' || idx < 0) continue;

        const char *ext = strrchr(name, '.');
        if (!ext || strcmp(ext, ".pam") != 0) continue;

        size_t len = strlen(dir_path) + 1 + strlen(name) + 1;
        char *path = malloc(len);
        if (!path) continue;
        snprintf(path, len, "%s/%s", dir_path, name);

        Icon icon = {0};
        int ok = load_pam_rgba(path, &icon);
        free(path);
        if (!ok) continue;

        bank_ensure(bank, (int)idx);
        if ((int)idx < bank->cap) {
            free(bank->items[idx].rgba);
            bank->items[idx] = icon;
        } else {
            free(icon.rgba);
        }
    }
    closedir(dir);
}

static void free_icons(IconBank *bank) {
    for (int i = 0; i < bank->cap; i++) free(bank->items[i].rgba);
    free(bank->items);
}

static void draw_card_base(uint8_t *canvas, int size) {
    memset(canvas, 0, (size_t)size * (size_t)size * 4);
    float r = (float)size * 0.5f;
    float r2 = r * r;
    float bw = (float)size * BORDER_FRAC;
    float inner = r - bw;
    float inner2 = inner * inner;

    for (int y = 0; y < size; y++) {
        float dy = ((float)y + 0.5f) - r;
        for (int x = 0; x < size; x++) {
            float dx = ((float)x + 0.5f) - r;
            float d2 = dx * dx + dy * dy;
            if (d2 > r2) continue;
            const uint8_t *col = (d2 > inner2) ? COL_BORDER : COL_BG;
            size_t p = ((size_t)y * (size_t)size + (size_t)x) * 4;
            canvas[p + 0] = col[0];
            canvas[p + 1] = col[1];
            canvas[p + 2] = col[2];
            canvas[p + 3] = 255;
        }
    }
}

static void blit_icon_rot(uint8_t *canvas, int size, const Icon *icon,
                          float cx, float cy, float d, float theta) {
    if (!icon || !icon->rgba || d < 1.0f) return;

    float maxdim = (float)(icon->w > icon->h ? icon->w : icon->h);
    float sx = (float)icon->w / maxdim;
    float sy = (float)icon->h / maxdim;
    float hw = d * sx * 0.5f;
    float hh = d * sy * 0.5f;

    float cs = cosf(theta), sn = sinf(theta);
    float ext = sqrtf(hw * hw + hh * hh) + 1.0f;

    int x0 = (int)floorf(cx - ext), x1 = (int)ceilf(cx + ext);
    int y0 = (int)floorf(cy - ext), y1 = (int)ceilf(cy + ext);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > size) x1 = size;
    if (y1 > size) y1 = size;

    for (int y = y0; y < y1; y++) {
        float py = (float)y + 0.5f - cy;
        for (int x = x0; x < x1; x++) {
            float px = (float)x + 0.5f - cx;

            float lx = px * cs + py * sn;
            float ly = -px * sn + py * cs;
            float u = lx / (hw * 2.0f) + 0.5f;
            float v = ly / (hh * 2.0f) + 0.5f;
            if (u < 0.0f || u >= 1.0f || v < 0.0f || v >= 1.0f) continue;

            float sxp = u * (float)icon->w - 0.5f;
            float syp = v * (float)icon->h - 0.5f;
            if (sxp < 0.0f) sxp = 0.0f;
            if (syp < 0.0f) syp = 0.0f;
            if (sxp > (float)(icon->w - 1)) sxp = (float)(icon->w - 1);
            if (syp > (float)(icon->h - 1)) syp = (float)(icon->h - 1);

            int ix0 = (int)sxp, iy0 = (int)syp;
            int ix1 = ix0 + 1 < icon->w ? ix0 + 1 : ix0;
            int iy1 = iy0 + 1 < icon->h ? iy0 + 1 : iy0;
            float fx = sxp - (float)ix0;
            float fy = syp - (float)iy0;

            const uint8_t *p00 = icon->rgba + ((size_t)iy0 * icon->w + ix0) * 4;
            const uint8_t *p10 = icon->rgba + ((size_t)iy0 * icon->w + ix1) * 4;
            const uint8_t *p01 = icon->rgba + ((size_t)iy1 * icon->w + ix0) * 4;
            const uint8_t *p11 = icon->rgba + ((size_t)iy1 * icon->w + ix1) * 4;

            float src[4];
            for (int c = 0; c < 4; c++) {
                float top = p00[c] * (1.0f - fx) + p10[c] * fx;
                float bot = p01[c] * (1.0f - fx) + p11[c] * fx;
                src[c] = top * (1.0f - fy) + bot * fy;
            }

            float alpha = src[3] / 255.0f;
            if (alpha <= 0.0f) continue;

            uint8_t *dst = canvas + ((size_t)y * size + x) * 4;
            dst[0] = (uint8_t)(src[0] * alpha + dst[0] * (1.0f - alpha));
            dst[1] = (uint8_t)(src[1] * alpha + dst[1] * (1.0f - alpha));
            dst[2] = (uint8_t)(src[2] * alpha + dst[2] * (1.0f - alpha));
            dst[3] = 255;
        }
    }
}

static float rlim_of(int size) {
    return (float)size * (0.5f - BORDER_FRAC - 0.01f);
}

static int fits(int size, int c, int m, float d) {
    float ro = rlim_of(size) - d * 0.5f;
    if (ro <= 0.0f) return 0;
    if (m > 1 && 2.0f * ro * sinf((float)M_PI / (float)m) < GAP * d) return 0;

    if (c == 1) {
        return ro >= d;
    }
    float ri = ro - GAP * d;
    if (ri <= 0.0f) return 0;
    if (2.0f * ri * sinf((float)M_PI / (float)c) < GAP * d) return 0;
    return 1;
}

static float solve_diameter(int size, int c, int m) {
    float lo = 0.0f, hi = 2.0f * rlim_of(size);
    for (int it = 0; it < 40; it++) {
        float mid = 0.5f * (lo + hi);
        if (fits(size, c, m, mid)) lo = mid;
        else hi = mid;
    }
    return lo;
}

static void place_layout(Spot *out, int size, int c, int m, float d) {
    float R = (float)size * 0.5f;
    float ro = rlim_of(size) - d * 0.5f;

    for (int j = 0; j < m; j++) {
        float ang = -(float)M_PI * 0.5f + 2.0f * (float)M_PI * (float)j / (float)m;
        out[c + j].x = R + cosf(ang) * ro;
        out[c + j].y = R + sinf(ang) * ro;
    }

    if (c == 1) {
        out[0].x = R;
        out[0].y = R;
    } else {
        float ri = ro - GAP * d;
        for (int i = 0; i < c; i++) {
            float ang = -(float)M_PI * 0.5f + 2.0f * (float)M_PI * (float)i / (float)c;
            out[i].x = R + cosf(ang) * ri;
            out[i].y = R + sinf(ang) * ri;
        }
    }
}

static void free_all(IconBank *bank, uint8_t *canvas, int *deck, Spot *spots) {
    free(spots);
    free(canvas);
    free_icons(bank);
    free(deck);
}

static void build_print_sheets(const char *out_dir, int num_cards, int card_size) {
    const int SHEET_W = 2480, SHEET_H = 3508, MARGIN = 120;
    const int CARD_PRINT = 700;   
    const int GAP_PX = 40;        

    int cols = (SHEET_W - 2 * MARGIN + GAP_PX) / (CARD_PRINT + GAP_PX);
    int rows = (SHEET_H - 2 * MARGIN + GAP_PX) / (CARD_PRINT + GAP_PX);
    int per_sheet = cols * rows;

    uint8_t *sheet = malloc((size_t)SHEET_W * (size_t)SHEET_H * 4);
    uint8_t *card = malloc((size_t)card_size * (size_t)card_size * 4);
    uint8_t *scaled = malloc((size_t)CARD_PRINT * (size_t)CARD_PRINT * 4);
    if (!sheet || !card || !scaled) {
        free(sheet); free(card); free(scaled);
        return;
    }

    int sheet_num = 0;
    for (int first = 0; first < num_cards; first += per_sheet, sheet_num++) {
        /* Fondo blanco opaco. */
        memset(sheet, 255, (size_t)SHEET_W * (size_t)SHEET_H * 4);

        for (int k = 0; k < per_sheet && first + k < num_cards; k++) {
            int c = first + k;
            char in_path[512];
            snprintf(in_path, sizeof(in_path), "%s/card_%03d.pam", out_dir, c);

            Icon img = {0};
            if (!load_pam_rgba(in_path, &img)) continue;

            /* Reescala la carta a CARD_PRINT con vecino más cercano. */
            for (int y = 0; y < CARD_PRINT; y++) {
                int sy = (y * img.h) / CARD_PRINT;
                for (int x = 0; x < CARD_PRINT; x++) {
                    int sx = (x * img.w) / CARD_PRINT;
                    const uint8_t *s = img.rgba + ((size_t)sy * img.w + sx) * 4;
                    uint8_t *d = scaled + ((size_t)y * CARD_PRINT + x) * 4;
                    d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
                }
            }
            free(img.rgba);

            /* Posición en la hoja. */
            int col = k % cols, row = k / cols;
            int ox = MARGIN + col * (CARD_PRINT + GAP_PX);
            int oy = MARGIN + row * (CARD_PRINT + GAP_PX);

            /* Mezcla alfa sobre el blanco. */
            for (int y = 0; y < CARD_PRINT; y++) {
                for (int x = 0; x < CARD_PRINT; x++) {
                    const uint8_t *s = scaled + ((size_t)y * CARD_PRINT + x) * 4;
                    float a = s[3] / 255.0f;
                    uint8_t *dst = sheet + ((size_t)(oy + y) * SHEET_W + (ox + x)) * 4;
                    dst[0] = (uint8_t)(s[0] * a + dst[0] * (1.0f - a));
                    dst[1] = (uint8_t)(s[1] * a + dst[1] * (1.0f - a));
                    dst[2] = (uint8_t)(s[2] * a + dst[2] * (1.0f - a));
                    dst[3] = 255;
                }
            }
        }

        char out_path[512];
        snprintf(out_path, sizeof(out_path), "%s/sheet_%03d.pam", out_dir, sheet_num);
        if (!write_pam_rgba(out_path, SHEET_W, SHEET_H, sheet))
            fprintf(stderr, "Failed writing %s\n", out_path);
        else
            printf("Hoja %d lista: %s (%d cartas)\n", sheet_num, out_path,
                   (num_cards - first) < per_sheet ? (num_cards - first) : per_sheet);
    }

    free(sheet);
    free(card);
    free(scaled);
}

int main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "--full") == 0) {
        const char *out_dir = (argc > 2) ? argv[2] : "cards";
        int num_cards = (argc > 3) ? atoi(argv[3]) : 57;
        build_print_sheets(out_dir, num_cards, 512);
        return 0;
    }
    int n = (argc > 1) ? atoi(argv[1]) : 7;
    const char *icon_dir = (argc > 2) ? argv[2] : "icons";
    const char *out_dir = (argc > 3) ? argv[3] : "cards";
    int card_size = (argc > 4) ? atoi(argv[4]) : 512;
    uint32_t seed = (argc > 5) ? (uint32_t)strtoul(argv[5], NULL, 10) : 0x5EED1234u;

    int num_cards = 0, portions = 0;
    int *deck = generar_spot_it(n, &num_cards, &portions);
    if (!deck) return 1;

    IconBank bank = {0};
    load_icons(icon_dir, &bank);

    const Icon *fallback = (bank.cap > 0 && bank.items[0].rgba) ? &bank.items[0] : NULL;
    if (!fallback) {
        fprintf(stderr, "No se encontró i0_*.pam en '%s'; se necesita como respaldo.\n", icon_dir);
        free_all(&bank, NULL, deck, NULL);
        return 1;
    }

    int needed = n * n + n + 1;
    int missing = 0;
    for (int i = 0; i < needed; i++) {
        if (i >= bank.cap || !bank.items[i].rgba) {
            if (missing < 5)
                fprintf(stderr, "Falta i%d_*.pam, se usa i0\n", i);
            missing++;
        }
    }
    if (missing > 0)
        fprintf(stderr, "Faltan %d de %d íconos; esos símbolos usan i0.\n", missing, needed);

    uint8_t *canvas = malloc((size_t)card_size * (size_t)card_size * 4);
    Spot *spots = malloc((size_t)portions * sizeof(Spot));
    if (!canvas || !spots) {
        free_all(&bank, canvas, deck, spots);
        return 1;
    }

    int c_center = (portions + 7) / 8;
    int m_ring = portions - c_center;

    float d = solve_diameter(card_size, c_center, m_ring);

    place_layout(spots, card_size, c_center, m_ring, d);

    float R_card = (float)card_size * 0.5f;
    float area_circ = (float)M_PI * R_card * R_card;
    float area_target = FILL_TOTAL * area_circ;

    float weights[portions];   
    float sizes[portions];     
    int perm[portions];        

    for (int c = 0; c < num_cards; c++) {
        draw_card_base(canvas, card_size);

        float wsum_ring = 0.0f;
        for (int p = 0; p < portions; p++) {
            weights[p] = rand_range(&seed, SIZE_MIN, 1.0f);
            if (p >= c_center) wsum_ring += weights[p] * weights[p];
        }

        float area_centro = (float)c_center * d * d;
        float area_resto = area_target - area_centro;
        if (area_resto < 0.0f) area_resto = 0.0f;

        float k_scale = (wsum_ring > 0.0f) ? sqrtf(area_resto / wsum_ring) : 0.0f;

        for (int p = 0; p < portions; p++) {
            if (p < c_center) {
                sizes[p] = d;
            } else {
                sizes[p] = k_scale * weights[p];
                if (sizes[p] > d) sizes[p] = d;
            }
        }

        for (int s = 0; s < portions; s++) perm[s] = s;
        for (int s = portions - 1; s > 0; s--) {
            int r = (int)rand_range(&seed, 0.0f, (float)(s + 1));
            if (r > s) r = s;
            int tmp = perm[s];
            perm[s] = perm[r];
            perm[r] = tmp;
        }

        for (int s = 0; s < portions; s++) {
            int idx = deck[c * portions + s];
            const Icon *icon = (idx < bank.cap && bank.items[idx].rgba)
                                   ? &bank.items[idx]
                                   : fallback;
            int pos = perm[s];
            float theta = rand_range(&seed, 0.0f, 2.0f * (float)M_PI);
            blit_icon_rot(canvas, card_size, icon,
                          spots[pos].x, spots[pos].y, sizes[pos], theta);
        }

        char out_path[512];
        snprintf(out_path, sizeof(out_path), "%s/card_%03d.pam", out_dir, c);
        if (!write_pam_rgba(out_path, card_size, card_size, canvas)) {
            fprintf(stderr, "Failed writing %s\n", out_path);
        }
    }

    free_all(&bank, canvas, deck, spots);
    return 0;
}
