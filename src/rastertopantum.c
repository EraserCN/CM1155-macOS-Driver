/*
 * rastertopantum.c — CUPS Raster to Pantum CM1150 / CM1155 PCL-XL Filter
 *
 * Reverse-engineered from Pantum CM1150/CM1155 Windows PCL6 Driver (V1.0.29).
 * Converts macOS CUPS Raster (application/vnd.cups-raster, produced by cgpdftoraster)
 * into Pantum PJL + HP-PCL XL 3.0 stream.
 */

#include <cups/cups.h>
#include <cups/raster.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* PCL-XL Data Type Tags */
#define PXL_UBYTE           0xc0
#define PXL_UINT16          0xc1
#define PXL_UINT32          0xc2
#define PXL_SINT16          0xc3
#define PXL_UBYTE_ARRAY     0xc8
#define PXL_UINT16_XY       0xd1
#define PXL_SINT16_XY       0xd3
#define PXL_REAL32_XY       0xd5
#define PXL_ATTR_UBYTE      0xf8
#define PXL_EMBEDDED_DATA   0xfa

/* PCL-XL Operators */
#define PXL_BEGIN_SESSION   0x41
#define PXL_END_SESSION     0x42
#define PXL_BEGIN_PAGE      0x43
#define PXL_END_PAGE        0x44
#define PXL_VENDOR_UNIQUE   0x46
#define PXL_OPEN_DATASOURCE 0x48
#define PXL_CLOSE_DATASOURCE 0x49
#define PXL_PUSH_GS         0x61
#define PXL_SET_COLOR_SPACE 0x6a
#define PXL_SET_CURSOR      0x6b
#define PXL_SET_DEFAULT_CTM 0x74
#define PXL_SET_PAGE_ORIGIN 0x75
#define PXL_SET_PAGE_ROT    0x76
#define PXL_SET_PAGE_SCALE  0x77
#define PXL_BEGIN_IMAGE     0xb0
#define PXL_READ_IMAGE      0xb1
#define PXL_END_IMAGE       0xb2

/* PCL-XL Attribute IDs */
#define PXL_ATTR_COLOR_SPACE        3
#define PXL_ATTR_MEDIA_SIZE         37
#define PXL_ATTR_MEDIA_SOURCE       38
#define PXL_ATTR_MEDIA_TYPE         39
#define PXL_ATTR_ORIENTATION        40
#define PXL_ATTR_PAGE_ANGLE         41
#define PXL_ATTR_PAGE_ORIGIN        42
#define PXL_ATTR_PAGE_SCALE         43
#define PXL_ATTR_CUSTOM_MEDIA_SIZE  47
#define PXL_ATTR_CUSTOM_MEDIA_UNITS 48
#define PXL_ATTR_PAGE_COPIES        49
#define PXL_ATTR_SIMPLEX_PAGE_MODE  52
#define PXL_ATTR_DUPLEX_PAGE_MODE   53
#define PXL_ATTR_DUPLEX_BINDING     54
#define PXL_ATTR_POINT              76
#define PXL_ATTR_COLOR_DEPTH        98
#define PXL_ATTR_BLOCK_HEIGHT       99
#define PXL_ATTR_COLOR_MAPPING      100
#define PXL_ATTR_COMPRESS_MODE      101
#define PXL_ATTR_DESTINATION_SIZE   103
#define PXL_ATTR_SOURCE_HEIGHT      107
#define PXL_ATTR_SOURCE_WIDTH       108
#define PXL_ATTR_START_LINE         109
#define PXL_ATTR_DATA_ORG           130
#define PXL_ATTR_MEASURE            134
#define PXL_ATTR_SOURCE_TYPE        136
#define PXL_ATTR_UNITS_PER_MEASURE  137
#define PXL_ATTR_ERROR_REPORT       143
#define PXL_ATTR_VU_EXTENSION       145
#define PXL_ATTR_VU_DATA_LENGTH     147

/* PCL-XL Enumerations */
#define PXL_INCH                    0
#define PXL_TENTHS_MM               2
#define PXL_PORTRAIT                0
#define PXL_SIMPLEX_FRONT           0
#define PXL_DUPLEX_HORIZONTAL       0
#define PXL_DUPLEX_VERTICAL         1
#define PXL_FRONT_MEDIA_SIDE        0
#define PXL_GRAY                    1
#define PXL_RGB                     2
#define PXL_DIRECT_PIXEL            0
#define PXL_8BIT                    2
#define PXL_NO_COMPRESSION          0
#define PXL_RLE_COMPRESSION         1
#define PXL_DEFAULT_DATASOURCE      0
#define PXL_BINARY_LOW_BYTE_FIRST   1
#define PXL_BACKCH_AND_ERRPAGE      3

/* Pantum proprietary PJL key extracted from cm1150PCL6dr.dll */
#define PANTUM_PJL_EP "ZmLSHpdGMieAUCcujVAjNoVRNCk="

/* cm1150PCL6dr.dll (0x402c30) XORs every byte sent to EngWritePrinter with 0xA5 */
#define PANTUM_WIRE_XOR 0xA5

#define STRIP_LINES 64

static void write_bytes(const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    uint8_t xbuf[4096];
    while (len > 0) {
        size_t chunk = len > sizeof(xbuf) ? sizeof(xbuf) : len;
        for (size_t i = 0; i < chunk; i++) {
            xbuf[i] = (uint8_t)(p[i] ^ PANTUM_WIRE_XOR);
        }
        size_t off = 0;
        while (off < chunk) {
            size_t n = fwrite(xbuf + off, 1, chunk - off, stdout);
            if (n == 0) return;
            off += n;
        }
        p += chunk;
        len -= chunk;
    }
}

static void write_fmt(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t len = (size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1;
        write_bytes(buf, len);
    }
}

static void put_u8(uint8_t v) {
    write_bytes(&v, 1);
}

static void put_u16(uint16_t v) {
    uint8_t b[2] = { (uint8_t)(v & 0xff), (uint8_t)(v >> 8) };
    write_bytes(b, 2);
}

static void put_s16(int16_t v) {
    put_u16((uint16_t)v);
}

static void put_u32(uint32_t v) {
    uint8_t b[4] = {
        (uint8_t)(v & 0xff),
        (uint8_t)((v >> 8) & 0xff),
        (uint8_t)((v >> 16) & 0xff),
        (uint8_t)((v >> 24) & 0xff)
    };
    write_bytes(b, 4);
}

static void pxl_attr_ubyte(uint8_t attr, uint8_t val) {
    put_u8(PXL_UBYTE);
    put_u8(val);
    put_u8(PXL_ATTR_UBYTE);
    put_u8(attr);
}

static void pxl_attr_uint16(uint8_t attr, uint16_t val) {
    put_u8(PXL_UINT16);
    put_u16(val);
    put_u8(PXL_ATTR_UBYTE);
    put_u8(attr);
}

static void pxl_attr_uint16_xy(uint8_t attr, uint16_t x, uint16_t y) {
    put_u8(PXL_UINT16_XY);
    put_u16(x);
    put_u16(y);
    put_u8(PXL_ATTR_UBYTE);
    put_u8(attr);
}

static void pxl_attr_sint16(uint8_t attr, int16_t val) {
    put_u8(PXL_SINT16);
    put_s16(val);
    put_u8(PXL_ATTR_UBYTE);
    put_u8(attr);
}

static void pxl_attr_uint32(uint8_t attr, uint32_t val) {
    put_u8(PXL_UINT32);
    put_u32(val);
    put_u8(PXL_ATTR_UBYTE);
    put_u8(attr);
}

static void pxl_attr_real32_xy(uint8_t attr, float x, float y) {
    uint32_t ux, uy;
    memcpy(&ux, &x, 4);
    memcpy(&uy, &y, 4);
    put_u8(PXL_REAL32_XY);
    put_u32(ux);
    put_u32(uy);
    put_u8(PXL_ATTR_UBYTE);
    put_u8(attr);
}

static void pxl_attr_sint16_xy(uint8_t attr, int16_t x, int16_t y) {
    put_u8(PXL_SINT16_XY);
    put_s16(x);
    put_s16(y);
    put_u8(PXL_ATTR_UBYTE);
    put_u8(attr);
}

static void pxl_attr_ubyte_str(uint8_t attr, const char *s) {
    size_t len = strlen(s);
    if (len > 255) len = 255;
    put_u8(PXL_UBYTE_ARRAY);
    put_u8(PXL_UINT16);
    put_u16((uint16_t)len);
    write_bytes(s, len);
    put_u8(PXL_ATTR_UBYTE);
    put_u8(attr);
}

/*
 * Map CUPS page size name to Pantum PJL paper name.
 */
static const char *map_pjl_paper(const char *cups_name) {
    if (!cups_name || !cups_name[0]) return "A4";
    if (strcasecmp(cups_name, "Letter") == 0 || strcasecmp(cups_name, "na_letter_8.5x11in") == 0)
        return "LETTER";
    if (strcasecmp(cups_name, "Legal") == 0 || strcasecmp(cups_name, "na_legal_8.5x14in") == 0)
        return "LEGAL";
    if (strcasecmp(cups_name, "Executive") == 0)
        return "EXEC";
    if (strcasecmp(cups_name, "A4") == 0 || strcasecmp(cups_name, "iso_a4_210x297mm") == 0)
        return "A4";
    if (strcasecmp(cups_name, "A5") == 0 || strcasecmp(cups_name, "iso_a5_148x210mm") == 0)
        return "A5";
    if (strcasecmp(cups_name, "A6") == 0 || strcasecmp(cups_name, "iso_a6_105x148mm") == 0)
        return "A6";
    if (strcasecmp(cups_name, "B5") == 0 || strcasecmp(cups_name, "jis_b5_182x257mm") == 0)
        return "JIS B5";
    if (strcasecmp(cups_name, "ISOB5") == 0 || strcasecmp(cups_name, "iso_b5_176x250mm") == 0)
        return "B5";
    if (strcasecmp(cups_name, "Env10") == 0 || strcasecmp(cups_name, "na_number-10_4.125x9.5in") == 0)
        return "COM10";
    if (strcasecmp(cups_name, "EnvDL") == 0 || strcasecmp(cups_name, "iso_dl_110x220mm") == 0)
        return "DL";
    if (strcasecmp(cups_name, "EnvC5") == 0 || strcasecmp(cups_name, "iso_c5_162x229mm") == 0)
        return "C5";
    if (strcasecmp(cups_name, "EnvC6") == 0 || strcasecmp(cups_name, "iso_c6_114x162mm") == 0)
        return "C6";
    if (strcasecmp(cups_name, "EnvMonarch") == 0)
        return "MONARCH";
    if (strcasecmp(cups_name, "Statement") == 0)
        return "STATEMENT";
    if (strcasecmp(cups_name, "Folio") == 0 || strcasecmp(cups_name, "FanFoldGermanLegal") == 0)
        return "FOLIO";
    if (strcasecmp(cups_name, "Oficio") == 0)
        return "OFICIO";
    if (strcasecmp(cups_name, "16K") == 0 || strcasecmp(cups_name, "prc_16k_195x270mm") == 0)
        return "16K";
    if (strcasecmp(cups_name, "32K") == 0)
        return "32K";
    return "CUSTOM";
}

static const char *map_pxl_media_name(const char *pjl_paper) {
    if (strcmp(pjl_paper, "EXEC") == 0) return "EXECUTIVE";
    if (strcmp(pjl_paper, "JIS B5") == 0) return "JIS B5";
    return pjl_paper;
}

static const char *map_pjl_mediatype(const char *cups_type) {
    if (!cups_type || !cups_type[0]) return "PLAIN";
    if (strcasecmp(cups_type, "Plain") == 0 || strcasecmp(cups_type, "Stationery") == 0)
        return "PLAIN";
    if (strcasecmp(cups_type, "Thick") == 0 || strcasecmp(cups_type, "Heavy") == 0)
        return "TOUGH";
    if (strcasecmp(cups_type, "Cardstock") == 0)
        return "CARDSTOCK";
    if (strcasecmp(cups_type, "Envelope") == 0)
        return "ENVELOPE";
    if (strcasecmp(cups_type, "Labels") == 0)
        return "LABELS";
    if (strcasecmp(cups_type, "Transparency") == 0)
        return "TRANSPARENCY";
    if (strcasecmp(cups_type, "Thin") == 0)
        return "TISSUE";
    if (strcasecmp(cups_type, "Cotton") == 0)
        return "Cotton";
    return "PLAIN";
}

static void sanitize_pjl_str(char *dst, size_t dst_sz, const char *src) {
    size_t i = 0;
    if (!src) src = "";
    while (*src && i + 1 < dst_sz) {
        char c = *src++;
        if (c == '"' || c == '\r' || c == '\n') c = '_';
        dst[i++] = c;
    }
    dst[i] = '\0';
}

/*
 * PackBits-style RLE encoder matching cm1150PCL6dr.dll (0x41b930):
 * Encodes one 4-byte-aligned scanline at a time with no 0x80 EOD byte.
 * Returns compressed byte count, or 0 if output would exceed max_out.
 */
static size_t rle_encode_line(const uint8_t *src, size_t len, uint8_t *dst, size_t max_out) {
    size_t i = 0, out = 0;
    while (i < len) {
        size_t run = 1;
        while (i + run < len && run < 128 && src[i + run] == src[i]) {
            run++;
        }
        if (run >= 3) {
            if (out + 2 > max_out) return 0;
            dst[out++] = (uint8_t)(int8_t)(1 - (int)run); /* -2..-127 */
            dst[out++] = src[i];
            i += run;
        } else {
            size_t lit_start = i;
            size_t lit = 0;
            while (i < len && lit < 128) {
                if (i + 2 < len && src[i] == src[i + 1] && src[i] == src[i + 2]) {
                    break;
                }
                i++;
                lit++;
            }
            if (lit == 0) {
                lit = 1;
                i++;
            }
            if (out + 1 + lit > max_out) return 0;
            dst[out++] = (uint8_t)(lit - 1); /* 0..127 */
            memcpy(dst + out, src + lit_start, lit);
            out += lit;
        }
    }
    return out;
}

static void emit_pjl_header(const cups_page_header2_t *hdr,
                            const char *user,
                            const char *title,
                            int copies,
                            int is_color,
                            int duplex,
                            int tumble,
                            const char *density) {
    char clean_user[64], clean_title[128];
    sanitize_pjl_str(clean_user, sizeof(clean_user), user && user[0] ? user : "macOS");
    sanitize_pjl_str(clean_title, sizeof(clean_title), title && title[0] ? title : "Document");

    const char *paper = map_pjl_paper(hdr->cupsPageSizeName);
    const char *mtype = map_pjl_mediatype(hdr->MediaType);

    write_fmt("\x1b%%-12345X@PJL COMMENT Version 3.0 For Windows 2000\r\n");
    write_fmt("@PJL EP=%s\r\n", PANTUM_PJL_EP);
    write_fmt("@PJL SET JOBCOPIES=%d\r\n", copies);
    write_fmt("@PJL SET JOBID=0\r\n");
    write_fmt("@PJL SET JOBNETIP= \r\n");
    write_fmt("@PJL SET JOBOWNER=\"%s\"\r\n", clean_user);
    write_fmt("@PJL SET JOB NAME=\"%s\"\r\n", clean_title);
    write_fmt("@PJL SET USERNAME=\"%s\"\r\n", clean_user);
    write_fmt("@PJL SET JOB PASSWORD=\r\n");
    write_fmt("@PJL SET QTY=1\r\n");
    write_fmt("@PJL SET COPIES=%d\r\n", copies);
    write_fmt("@PJL SET DUPLEX=%s\r\n", duplex ? "ON" : "OFF");
    write_fmt("@PJL SET BINDING=%s\r\n", tumble ? "SHORTEDGE" : "LONGEDGE");
    write_fmt("@PJL SET PAPERTYPE=%s\r\n", mtype);
    if (hdr->ManualFeed) {
        write_fmt("@PJL SET MANUALFEED=ON\r\n");
    }
    write_fmt("@PJL SET LCOLORMODEL=%s\r\n", is_color ? "CMYK" : "BLACK");
    write_fmt("@PJL SET RENDERMODE=%s\r\n", is_color ? "COLOR" : "GRAYSCALE");
    write_fmt("@PJL SET IMAGERGB=USEPRINTERCOF\r\n");
    write_fmt("@PJL SET USEPRINTERCOF=ON\r\n");
    write_fmt("@PJL SET DENSITY=%s\r\n", density);
    write_fmt("@PJL SET COLORBALANCE=USEPRINTERCOF\r\n");
    write_fmt("@PJL SET JOBTYPE=OFF\r\n");
    write_fmt("@PJL SET PRINTMODE=1\r\n");
    write_fmt("@PJL SET PAPER=%s\r\n", paper);
    write_fmt("@PJL SET RESOLUTION=%u\r\n", hdr->HWResolution[0] ? hdr->HWResolution[0] : 600);
    write_fmt("@PJL SET BITSPERPIXEL=%d\r\n", is_color ? 2 : 1);
    write_fmt("@PJL SET TONERMODULUS=\"011E24262F50101E2020282C2020202020202020202020202020202020140A20\"\r\n");
    write_fmt("@PJL SET FINE=OFF\r\n");
    write_fmt("@PJL ENTER LANGUAGE=PCLXL\r\n");
    write_fmt(") HP-PCL XL;3;0;Comment Copyright 2020 Zhuhai Pantum Technology Company\n");
}

static void emit_pxl_begin_session(uint16_t xdpi, uint16_t ydpi) {
    pxl_attr_ubyte(PXL_ATTR_MEASURE, PXL_INCH);
    pxl_attr_uint16_xy(PXL_ATTR_UNITS_PER_MEASURE, xdpi, ydpi);
    pxl_attr_ubyte(PXL_ATTR_ERROR_REPORT, PXL_BACKCH_AND_ERRPAGE);
    put_u8(PXL_BEGIN_SESSION);

    pxl_attr_ubyte(PXL_ATTR_SOURCE_TYPE, PXL_DEFAULT_DATASOURCE);
    pxl_attr_ubyte(PXL_ATTR_DATA_ORG, PXL_BINARY_LOW_BYTE_FIRST);
    put_u8(PXL_OPEN_DATASOURCE);

    /* VendorUnique block emitted by cm1150PCL6dr.dll (0x416440) */
    pxl_attr_uint32(PXL_ATTR_VU_EXTENSION, 0x68702002u);
    pxl_attr_ubyte(PXL_ATTR_VU_DATA_LENGTH, 0);
    put_u8(PXL_VENDOR_UNIQUE);
}

static void emit_pxl_end_session(void) {
    put_u8(PXL_CLOSE_DATASOURCE);
    put_u8(PXL_END_SESSION);
    write_fmt("\x1b%%-12345X@PJL EOJ\r\n\x1b%%-12345X");
    fflush(stdout);
}

static void emit_pxl_begin_page(const cups_page_header2_t *hdr,
                                int page_num,
                                int duplex,
                                int tumble) {
    const char *pjl_paper = map_pjl_paper(hdr->cupsPageSizeName);

    pxl_attr_ubyte(PXL_ATTR_ORIENTATION, PXL_PORTRAIT);

    if (duplex) {
        pxl_attr_ubyte(PXL_ATTR_DUPLEX_PAGE_MODE,
                       tumble ? PXL_DUPLEX_HORIZONTAL : PXL_DUPLEX_VERTICAL);
        pxl_attr_ubyte(PXL_ATTR_DUPLEX_BINDING, (page_num % 2 == 1) ? 0 : 1);
    } else {
        pxl_attr_ubyte(PXL_ATTR_SIMPLEX_PAGE_MODE, PXL_SIMPLEX_FRONT);
    }

    pxl_attr_ubyte(PXL_ATTR_MEDIA_SOURCE, hdr->ManualFeed ? 2 : 1);
    pxl_attr_ubyte_str(PXL_ATTR_MEDIA_TYPE, map_pjl_mediatype(hdr->MediaType));

    if (strcmp(pjl_paper, "CUSTOM") == 0) {
        /* CustomMediaSize in tenths of a mm (1 pt = 254/72 tenths of mm) */
        float w_tmm = (float)(hdr->cupsPageSize[0] * 254.0 / 72.0);
        float h_tmm = (float)(hdr->cupsPageSize[1] * 254.0 / 72.0);
        pxl_attr_real32_xy(PXL_ATTR_CUSTOM_MEDIA_SIZE, w_tmm, h_tmm);
        pxl_attr_ubyte(PXL_ATTR_CUSTOM_MEDIA_UNITS, PXL_TENTHS_MM);
    } else {
        pxl_attr_ubyte_str(PXL_ATTR_MEDIA_SIZE, map_pxl_media_name(pjl_paper));
    }

    put_u8(PXL_BEGIN_PAGE);
    put_u8(PXL_PUSH_GS);

    put_u8(PXL_SET_DEFAULT_CTM);
    pxl_attr_sint16_xy(PXL_ATTR_PAGE_ORIGIN, 0, 0);
    put_u8(PXL_SET_PAGE_ORIGIN);
    pxl_attr_sint16(PXL_ATTR_PAGE_ANGLE, 0);
    put_u8(PXL_SET_PAGE_ROT);
    pxl_attr_real32_xy(PXL_ATTR_PAGE_SCALE, 1.0f, 1.0f);
    put_u8(PXL_SET_PAGE_SCALE);
}

int main(int argc, char *argv[]) {
    if (argc < 6 || argc > 7) {
        fprintf(stderr, "Usage: %s job-id user title copies options [file]\n", argv[0]);
        return 1;
    }

    int fd = 0;
    if (argc == 7) {
        fd = open(argv[6], O_RDONLY);
        if (fd < 0) {
            perror("ERROR: Unable to open raster file");
            return 1;
        }
    }

    int copies = atoi(argv[4]);
    if (copies < 1) copies = 1;

    cups_option_t *options = NULL;
    int num_options = cupsParseOptions(argv[5], 0, &options);
    const char *density_opt = cupsGetOption("PantumDensity", num_options, options);
    const char *density = "LEVEL2";
    if (density_opt) {
        if (strcasecmp(density_opt, "Light") == 0) density = "LEVEL0";
        else if (strcasecmp(density_opt, "Dark") == 0) density = "LEVEL4";
    }

    int opt_duplex = -1;
    int opt_tumble = 0;
    const char *duplex_opt = cupsGetOption("Duplex", num_options, options);
    const char *sides_opt = cupsGetOption("sides", num_options, options);
    if (duplex_opt) {
        if (strcasecmp(duplex_opt, "DuplexNoTumble") == 0) { opt_duplex = 1; opt_tumble = 0; }
        else if (strcasecmp(duplex_opt, "DuplexTumble") == 0) { opt_duplex = 1; opt_tumble = 1; }
        else if (strcasecmp(duplex_opt, "None") == 0) { opt_duplex = 0; }
    } else if (sides_opt) {
        if (strcasecmp(sides_opt, "two-sided-long-edge") == 0) { opt_duplex = 1; opt_tumble = 0; }
        else if (strcasecmp(sides_opt, "two-sided-short-edge") == 0) { opt_duplex = 1; opt_tumble = 1; }
        else if (strcasecmp(sides_opt, "one-sided") == 0) { opt_duplex = 0; }
    }

    cups_raster_t *ras = cupsRasterOpen(fd, CUPS_RASTER_READ);
    if (!ras) {
        fprintf(stderr, "ERROR: Unable to open CUPS raster stream\n");
        cupsFreeOptions(num_options, options);
        if (fd > 0) close(fd);
        return 1;
    }

    cups_page_header2_t header;
    int page = 0;
    int session_started = 0;
    uint8_t *strip_buf = NULL;
    uint8_t *rle_buf = NULL;
    size_t strip_cap = 0;

    while (cupsRasterReadHeader2(ras, &header)) {
        page++;
        uint32_t width = header.cupsWidth;
        uint32_t height = header.cupsHeight;
        uint32_t bpl = header.cupsBytesPerLine;
        uint16_t xdpi = (uint16_t)(header.HWResolution[0] ? header.HWResolution[0] : 600);
        uint16_t ydpi = (uint16_t)(header.HWResolution[1] ? header.HWResolution[1] : 600);

        int is_color = (header.cupsColorSpace == CUPS_CSPACE_RGB ||
                        header.cupsColorSpace == CUPS_CSPACE_SRGB ||
                        header.cupsColorSpace == CUPS_CSPACE_ADOBERGB);
        int invert_k = (header.cupsColorSpace == CUPS_CSPACE_K);
        int duplex = (opt_duplex >= 0) ? opt_duplex : (header.Duplex ? 1 : 0);
        int tumble = (opt_duplex >= 0) ? opt_tumble : (header.Tumble ? 1 : 0);

        if (!session_started) {
            emit_pjl_header(&header, argv[2], argv[3], copies, is_color, duplex, tumble, density);
            emit_pxl_begin_session(xdpi, ydpi);
            session_started = 1;
        }

        fprintf(stderr, "PAGE: %d %d\n", page, 1);

        emit_pxl_begin_page(&header, page, duplex, tumble);
        pxl_attr_ubyte(PXL_ATTR_COLOR_SPACE, is_color ? PXL_RGB : PXL_GRAY);
        put_u8(PXL_SET_COLOR_SPACE);

        pxl_attr_sint16_xy(PXL_ATTR_POINT, 0, 0);
        put_u8(PXL_SET_CURSOR);

        /* PCL-XL BeginImage (exact order from cm1150PCL6dr.dll 0x4160c0) */
        pxl_attr_ubyte(PXL_ATTR_COLOR_MAPPING, PXL_DIRECT_PIXEL);
        pxl_attr_ubyte(PXL_ATTR_COLOR_DEPTH, PXL_8BIT);
        pxl_attr_uint16(PXL_ATTR_SOURCE_WIDTH, (uint16_t)width);
        pxl_attr_uint16(PXL_ATTR_SOURCE_HEIGHT, (uint16_t)height);
        pxl_attr_uint16_xy(PXL_ATTR_DESTINATION_SIZE, (uint16_t)width, (uint16_t)height);
        put_u8(PXL_BEGIN_IMAGE);

        /* PCL-XL ReadImage requires each scanline padded to a 4-byte boundary! */
        size_t out_bpl = is_color ? (size_t)width * 3 : (size_t)width;
        size_t padded_bpl = (out_bpl + 3) & ~(size_t)3;
        size_t needed = padded_bpl * STRIP_LINES;
        if (needed > strip_cap) {
            strip_buf = (uint8_t *)realloc(strip_buf, needed);
            rle_buf = (uint8_t *)realloc(rle_buf, needed);
            if (!strip_buf || !rle_buf) {
                fprintf(stderr, "ERROR: Out of memory\n");
                return 1;
            }
            strip_cap = needed;
        }

        uint8_t *line_tmp = (uint8_t *)malloc(bpl);
        if (!line_tmp) {
            fprintf(stderr, "ERROR: Out of memory\n");
            return 1;
        }

        uint32_t y = 0;
        while (y < height) {
            uint32_t lines_in_strip = height - y;
            if (lines_in_strip > STRIP_LINES) lines_in_strip = STRIP_LINES;

            size_t rle_total = 0;
            int rle_ok = 1;

            for (uint32_t sy = 0; sy < lines_in_strip; sy++) {
                if (cupsRasterReadPixels(ras, line_tmp, bpl) != bpl) {
                    memset(line_tmp, invert_k ? 0x00 : 0xff, bpl);
                }
                uint8_t *dst = strip_buf + sy * padded_bpl;
                if (is_color) {
                    if (header.cupsBitsPerPixel == 32) {
                        for (uint32_t x = 0; x < width; x++) {
                            dst[x * 3 + 0] = line_tmp[x * 4 + 0];
                            dst[x * 3 + 1] = line_tmp[x * 4 + 1];
                            dst[x * 3 + 2] = line_tmp[x * 4 + 2];
                        }
                    } else {
                        memcpy(dst, line_tmp, out_bpl);
                    }
                } else {
                    if (invert_k) {
                        for (uint32_t x = 0; x < width; x++) {
                            dst[x] = (uint8_t)(255 - line_tmp[x]);
                        }
                    } else {
                        memcpy(dst, line_tmp, out_bpl);
                    }
                }
                if (padded_bpl > out_bpl) {
                    memset(dst + out_bpl, 0, padded_bpl - out_bpl);
                }
                if (rle_ok) {
                    size_t max_rem = (lines_in_strip * padded_bpl - 1) - rle_total;
                    size_t line_comp = rle_encode_line(dst, padded_bpl, rle_buf + rle_total, max_rem);
                    if (line_comp == 0) {
                        rle_ok = 0;
                    } else {
                        rle_total += line_comp;
                    }
                }
            }

            size_t raw_len = lines_in_strip * padded_bpl;
            if (rle_total == 0 || rle_total >= raw_len) rle_ok = 0;

            pxl_attr_uint16(PXL_ATTR_START_LINE, (uint16_t)y);
            pxl_attr_uint16(PXL_ATTR_BLOCK_HEIGHT, (uint16_t)lines_in_strip);
            pxl_attr_ubyte(PXL_ATTR_COMPRESS_MODE,
                           rle_ok ? PXL_RLE_COMPRESSION : PXL_NO_COMPRESSION);
            put_u8(PXL_READ_IMAGE);

            put_u8(PXL_EMBEDDED_DATA);
            if (rle_ok) {
                put_u32((uint32_t)rle_total);
                write_bytes(rle_buf, rle_total);
            } else {
                put_u32((uint32_t)raw_len);
                write_bytes(strip_buf, raw_len);
            }

            y += lines_in_strip;
        }

        free(line_tmp);

        put_u8(PXL_END_IMAGE);

        pxl_attr_uint16(PXL_ATTR_PAGE_COPIES, 1);
        put_u8(PXL_END_PAGE);
    }

    if (session_started) {
        emit_pxl_end_session();
    }

    free(strip_buf);
    free(rle_buf);
    cupsRasterClose(ras);
    cupsFreeOptions(num_options, options);
    if (fd > 0) close(fd);

    return 0;
}
