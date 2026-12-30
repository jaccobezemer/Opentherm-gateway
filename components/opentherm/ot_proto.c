// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ot_proto.h"
#include <stdio.h>
#include <string.h>

// Tabel met alle data-ID's uit de OpenTherm 2.2-specificatie die in de praktijk
// voorkomen. Gaten blijven {NULL} — die worden getoond als "ID <n>".
static const ot_msg_info_t OT_MSG_INFO[256] = {
    [0]   = { "Status",                      "",      OT_FMT_FLAG8_FLAG8 },
    [1]   = { "CH setpoint",                 "°C", OT_FMT_F88 },
    [2]   = { "Master config",               "",      OT_FMT_FLAG8_U8 },
    [3]   = { "Slave config",                "",      OT_FMT_FLAG8_U8 },
    [4]   = { "Remote command",              "",      OT_FMT_U8_U8 },
    [5]   = { "Fault flags / OEM code",      "",      OT_FMT_FLAG8_U8 },
    [6]   = { "Remote parameter flags",      "",      OT_FMT_FLAG8_FLAG8 },
    [7]   = { "Cooling control",             "%",     OT_FMT_F88 },
    [8]   = { "CH2 setpoint",                "°C", OT_FMT_F88 },
    [9]   = { "Remote override setpoint",    "°C", OT_FMT_F88 },
    [10]  = { "TSP count",                   "",      OT_FMT_U8_U8 },
    [11]  = { "TSP index/value",             "",      OT_FMT_U8_U8 },
    [12]  = { "Fault buffer size",           "",      OT_FMT_U8_U8 },
    [13]  = { "Fault buffer index/value",    "",      OT_FMT_U8_U8 },
    [14]  = { "Max relative modulation",     "%",     OT_FMT_F88 },
    [15]  = { "Max capacity / min mod",      "",      OT_FMT_U8_U8 },
    [16]  = { "Room setpoint",               "°C", OT_FMT_F88 },
    [17]  = { "Relative modulation",         "%",     OT_FMT_F88 },
    [18]  = { "CH water pressure",           "bar",   OT_FMT_F88 },
    [19]  = { "DHW flow rate",               "l/min", OT_FMT_F88 },
    [20]  = { "Day / time",                  "",      OT_FMT_U8_U8 },
    [21]  = { "Date",                        "",      OT_FMT_U8_U8 },
    [22]  = { "Year",                        "",      OT_FMT_U16 },
    [23]  = { "Room setpoint CH2",           "°C", OT_FMT_F88 },
    [24]  = { "Room temperature",            "°C", OT_FMT_F88 },
    [25]  = { "Boiler flow temperature",     "°C", OT_FMT_F88 },
    [26]  = { "DHW temperature",             "°C", OT_FMT_F88 },
    [27]  = { "Outside temperature",         "°C", OT_FMT_F88 },
    [28]  = { "Return water temperature",    "°C", OT_FMT_F88 },
    [29]  = { "Solar storage temperature",   "°C", OT_FMT_F88 },
    [30]  = { "Solar collector temperature", "°C", OT_FMT_S16 },
    [31]  = { "Flow temperature CH2",        "°C", OT_FMT_F88 },
    [32]  = { "DHW2 temperature",            "°C", OT_FMT_F88 },
    [33]  = { "Exhaust temperature",         "°C", OT_FMT_S16 },
    [34]  = { "Heat exchanger temperature",  "°C", OT_FMT_F88 },
    [35]  = { "Fan speed",                   "rpm",   OT_FMT_U8_U8 },
    [36]  = { "Flame current",               "µA", OT_FMT_F88 },
    [37]  = { "Room temperature CH2",        "°C", OT_FMT_F88 },
    [38]  = { "Relative humidity",           "%",     OT_FMT_U8_U8 },
    [48]  = { "DHW setpoint bounds",         "°C", OT_FMT_S8_S8 },
    [49]  = { "Max CH setpoint bounds",      "°C", OT_FMT_S8_S8 },
    [50]  = { "OTC curve ratio bounds",      "",      OT_FMT_S8_S8 },
    [56]  = { "DHW setpoint",                "°C", OT_FMT_F88 },
    [57]  = { "Max CH water setpoint",       "°C", OT_FMT_F88 },
    [58]  = { "OTC heat curve ratio",        "",      OT_FMT_F88 },
    [70]  = { "Status V/H",                  "",      OT_FMT_FLAG8_FLAG8 },
    [71]  = { "Control setpoint V/H",        "%",     OT_FMT_U8_U8 },
    [72]  = { "Fault flags V/H",             "",      OT_FMT_FLAG8_U8 },
    [73]  = { "Diagnostic code V/H",         "",      OT_FMT_U16 },
    [74]  = { "Config V/H",                  "",      OT_FMT_FLAG8_U8 },
    [77]  = { "Relative ventilation",        "%",     OT_FMT_U8_U8 },
    [78]  = { "Relative humidity exhaust",   "%",     OT_FMT_U8_U8 },
    [79]  = { "CO2 level",                   "ppm",   OT_FMT_U16 },
    [80]  = { "Supply inlet temperature",    "°C", OT_FMT_F88 },
    [81]  = { "Supply outlet temperature",   "°C", OT_FMT_F88 },
    [82]  = { "Exhaust inlet temperature",   "°C", OT_FMT_F88 },
    [83]  = { "Exhaust outlet temperature",  "°C", OT_FMT_F88 },
    [84]  = { "Exhaust fan speed",           "rpm",   OT_FMT_U16 },
    [85]  = { "Supply fan speed",            "rpm",   OT_FMT_U16 },
    [100] = { "Remote override function",    "",      OT_FMT_FLAG8_U8 },
    [113] = { "Unsuccessful burner starts",  "",      OT_FMT_U16 },
    [114] = { "Flame low signal count",      "",      OT_FMT_U16 },
    [115] = { "OEM diagnostic code",         "",      OT_FMT_U16 },
    [116] = { "Burner starts",               "",      OT_FMT_U16 },
    [117] = { "CH pump starts",              "",      OT_FMT_U16 },
    [118] = { "DHW pump/valve starts",       "",      OT_FMT_U16 },
    [119] = { "DHW burner starts",           "",      OT_FMT_U16 },
    [120] = { "Burner operation hours",      "h",     OT_FMT_U16 },
    [121] = { "CH pump operation hours",     "h",     OT_FMT_U16 },
    [122] = { "DHW pump/valve hours",        "h",     OT_FMT_U16 },
    [123] = { "DHW burner operation hours",  "h",     OT_FMT_U16 },
    [124] = { "OpenTherm version master",    "",      OT_FMT_F88 },
    [125] = { "OpenTherm version slave",     "",      OT_FMT_F88 },
    [126] = { "Master version & type",       "",      OT_FMT_U8_U8 },
    [127] = { "Slave version & type",        "",      OT_FMT_U8_U8 },
};

static const char *const MSG_TYPE_NAMES[8] = {
    "READ-DATA", "WRITE-DATA", "INVALID-DATA", "RESERVED",
    "READ-ACK",  "WRITE-ACK",  "DATA-INVALID", "UNKNOWN-DATAID",
};

bool ot_parity_ok(uint32_t raw)
{
    // Even pariteit: het totale aantal enen (inclusief bit 31) moet even zijn.
    return __builtin_parity(raw) == 0;
}

uint32_t ot_apply_parity(uint32_t raw)
{
    raw &= 0x7FFFFFFFu;
    if (__builtin_parity(raw)) raw |= 0x80000000u;
    return raw;
}

esp_err_t ot_frame_parse(uint32_t raw, ot_frame_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;

    out->raw  = raw;
    out->type = (ot_msg_type_t)((raw >> 28) & 0x07);
    out->id   = (uint8_t)((raw >> 16) & 0xFF);
    out->data = (uint16_t)(raw & 0xFFFF);

    return ot_parity_ok(raw) ? ESP_OK : ESP_ERR_INVALID_CRC;
}

uint32_t ot_frame_build(ot_msg_type_t type, uint8_t id, uint16_t data)
{
    uint32_t raw = ((uint32_t)(type & 0x07) << 28) | ((uint32_t)id << 16) | data;
    return ot_apply_parity(raw);
}

bool ot_is_request_type(ot_msg_type_t type)
{
    return type == OT_MSG_READ_DATA || type == OT_MSG_WRITE_DATA ||
           type == OT_MSG_INVALID_DATA;
}

bool ot_is_response_type(ot_msg_type_t type)
{
    return type == OT_MSG_READ_ACK || type == OT_MSG_WRITE_ACK ||
           type == OT_MSG_DATA_INVALID || type == OT_MSG_UNKNOWN_DATAID;
}

float ot_f88(uint16_t data)
{
    return (float)(int16_t)data / 256.0f;
}

int16_t ot_s16(uint16_t data)
{
    return (int16_t)data;
}

const ot_msg_info_t *ot_msg_info(uint8_t id)
{
    return &OT_MSG_INFO[id];
}

const char *ot_msg_name(uint8_t id)
{
    // Niet thread-safe, maar alleen gebruikt vanuit de webserver-taak.
    static char fallback[12];
    if (OT_MSG_INFO[id].name) return OT_MSG_INFO[id].name;
    snprintf(fallback, sizeof(fallback), "ID %u", id);
    return fallback;
}

const char *ot_msg_type_name(ot_msg_type_t type)
{
    return MSG_TYPE_NAMES[type & 0x07];
}

// Voegt " naam" toe aan buf zolang er ruimte is.
static void append_flag(char *buf, size_t buflen, const char *name, bool first)
{
    size_t used = strlen(buf);
    if (used + strlen(name) + 2 >= buflen) return;
    if (!first) strcat(buf, " ");
    strcat(buf, name);
}

static int format_status(uint16_t data, char *buf, size_t buflen)
{
    buf[0] = '\0';
    bool first = true;
    static const struct { uint16_t mask; const char *name; } FLAGS[] = {
        { OT_STATUS_M_CH_ENABLE,      "CHen"   },
        { OT_STATUS_M_DHW_ENABLE,     "DHWen"  },
        { OT_STATUS_M_COOLING_ENABLE, "Coolen" },
        { OT_STATUS_M_OTC_ACTIVE,     "OTC"    },
        { OT_STATUS_M_CH2_ENABLE,     "CH2en"  },
        { OT_STATUS_S_FAULT,          "FAULT"  },
        { OT_STATUS_S_CH_ACTIVE,      "CH"     },
        { OT_STATUS_S_DHW_ACTIVE,     "DHW"    },
        { OT_STATUS_S_FLAME,          "flame"  },
        { OT_STATUS_S_COOLING,        "cool"   },
        { OT_STATUS_S_CH2_ACTIVE,     "CH2"    },
        { OT_STATUS_S_DIAGNOSTIC,     "diag"   },
    };
    for (size_t i = 0; i < sizeof(FLAGS) / sizeof(FLAGS[0]); i++) {
        if (data & FLAGS[i].mask) {
            append_flag(buf, buflen, FLAGS[i].name, first);
            first = false;
        }
    }
    if (first) strlcpy(buf, "-", buflen);
    return (int)strlen(buf);
}

int ot_format_value(const ot_frame_t *f, char *buf, size_t buflen)
{
    if (!f || !buf || buflen == 0) return 0;

    const ot_msg_info_t *info = ot_msg_info(f->id);
    const char *unit = (info->unit && info->unit[0]) ? info->unit : NULL;

    if (f->id == OT_ID_STATUS) return format_status(f->data, buf, buflen);

    switch (info->fmt) {
    case OT_FMT_F88:
        return snprintf(buf, buflen, "%.2f%s%s", ot_f88(f->data),
                        unit ? " " : "", unit ? unit : "");
    case OT_FMT_S16:
        return snprintf(buf, buflen, "%d%s%s", ot_s16(f->data),
                        unit ? " " : "", unit ? unit : "");
    case OT_FMT_U16:
        return snprintf(buf, buflen, "%u%s%s", f->data,
                        unit ? " " : "", unit ? unit : "");
    case OT_FMT_U8_U8:
    case OT_FMT_FLAG8_U8:
        return snprintf(buf, buflen, "%u/%u", f->data >> 8, f->data & 0xFF);
    case OT_FMT_S8_S8:
        return snprintf(buf, buflen, "%d/%d", (int8_t)(f->data >> 8), (int8_t)(f->data & 0xFF));
    case OT_FMT_FLAG8_FLAG8:
        return snprintf(buf, buflen, "%02X %02X", f->data >> 8, f->data & 0xFF);
    default:
        return snprintf(buf, buflen, "0x%04X", f->data);
    }
}
