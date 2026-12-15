/*
 * TCS34725 virtual color sensor for Wokwi Custom Chips.
 * Author: Doni Rivaldo Simamora
 *
 * Register-level model, based on the ams TCS3472 datasheet.
 * RGBC controls represent counts at 50.4 ms / 4x by default.
 * Exposure scaling can be disabled for direct (ADC-limited) test inputs.
 * Timing and optical behavior are simplified; this is not a calibrated sensor.
 */

#include "wokwi-api.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TCS34725_ADDRESS 0x29
#define TCS34725_ID      0x44
#define STEP_US          2400u
#define WARMUP_NS        2400000ull
#define REFERENCE_EXPOSURE 84u  /* 21 integration steps * 4x gain */

enum {
    REG_ENABLE  = 0x00,
    REG_ATIME   = 0x01,
    REG_WTIME   = 0x03,
    REG_AILTL   = 0x04,
    REG_AILTH   = 0x05,
    REG_AIHTL   = 0x06,
    REG_AIHTH   = 0x07,
    REG_PERS    = 0x0C,
    REG_CONFIG  = 0x0D,
    REG_CONTROL = 0x0F,
    REG_ID      = 0x12,
    REG_STATUS  = 0x13,
    REG_CDATAL  = 0x14,
    REG_RDATAL  = 0x16,
    REG_GDATAL  = 0x18,
    REG_BDATAL  = 0x1A,
    REG_COUNT   = 0x20
};

enum {
    ENABLE_PON  = 0x01,
    ENABLE_AEN  = 0x02,
    ENABLE_WEN  = 0x08,
    ENABLE_AIEN = 0x10,
    STATUS_AVALID = 0x01,
    STATUS_AINT   = 0x10,
    CONFIG_WLONG  = 0x02
};

typedef enum {
    PHASE_IDLE,
    PHASE_WARMUP,
    PHASE_WAIT,
    PHASE_INTEGRATE
} phase_t;

typedef enum {
    PROTOCOL_REPEAT,
    PROTOCOL_AUTO_INCREMENT
} protocol_t;

typedef struct {
    uint8_t regs[REG_COUNT];
    uint8_t pointer;
    protocol_t protocol;
    bool first_write;
    bool special_command;
    bool word_compat;
    uint8_t word_start;
    uint8_t read_data[8];

    pin_t interrupt_pin;
    timer_t measurement_timer;
    phase_t phase;
    uint64_t ready_at_ns;

    uint16_t active_cycles;
    uint8_t active_gain;
    uint8_t outside_count;

    uint32_t attr_red;
    uint32_t attr_green;
    uint32_t attr_blue;
    uint32_t attr_clear;
    uint32_t attr_scale;
} chip_state_t;

static const uint8_t gain_values[4] = {1, 4, 16, 60};
static const uint8_t persistence_cycles[16] = {
    0, 1, 2, 3, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60
};

static uint16_t get_register16(const chip_state_t *chip, uint8_t reg) {
    return (uint16_t)(chip->regs[reg] | ((uint16_t)chip->regs[reg + 1] << 8));
}

static void set_register16(chip_state_t *chip, uint8_t reg, uint16_t value) {
    chip->regs[reg] = (uint8_t)value;
    chip->regs[reg + 1] = (uint8_t)(value >> 8);
}

static bool adc_enabled(const chip_state_t *chip) {
    return (chip->regs[REG_ENABLE] & (ENABLE_PON | ENABLE_AEN)) == (ENABLE_PON | ENABLE_AEN);
}

static uint16_t integration_cycles(const chip_state_t *chip) {
    return (uint16_t)(256u - chip->regs[REG_ATIME]);
}

static uint32_t wait_time_us(const chip_state_t *chip) {
    uint32_t us = (256u - chip->regs[REG_WTIME]) * STEP_US;
    if (chip->regs[REG_CONFIG] & CONFIG_WLONG) {
        us *= 12u;
    }
    return us;
}

/* Open-drain INT: drive LOW when asserted; otherwise release the line. */
static void update_interrupt_pin(chip_state_t *chip) {
    const bool asserted = (chip->regs[REG_ENABLE] & ENABLE_AIEN) && (chip->regs[REG_STATUS] & STATUS_AINT);
    pin_mode(chip->interrupt_pin, asserted ? OUTPUT_LOW : INPUT);
}

static void clear_interrupt(chip_state_t *chip) {
    chip->regs[REG_STATUS] &= (uint8_t)~STATUS_AINT;
    chip->outside_count = 0;
    update_interrupt_pin(chip);
}

static void evaluate_interrupt(chip_state_t *chip, uint16_t clear) {
    const uint8_t persistence = chip->regs[REG_PERS] & 0x0F;
    const uint16_t low = get_register16(chip, REG_AILTL);
    const uint16_t high = get_register16(chip, REG_AIHTL);

    // If thresholds are inverted, only the low threshold is evaluated.
    const bool outside = clear < low || (low <= high && clear > high);
    if (persistence == 0) {
        chip->regs[REG_STATUS] |= STATUS_AINT;
    } 
    else if (outside) {
        if (chip->outside_count < 60) {
            ++chip->outside_count;
        }

        if (chip->outside_count >= persistence_cycles[persistence]) {
            chip->regs[REG_STATUS] |= STATUS_AINT;
        }
    } 
    else {
        chip->outside_count = 0;
    }

    // AINT remains latched until the E6 special command.
    // AIEN gates the output pin, not the threshold evaluation.
    update_interrupt_pin(chip);
}

static uint16_t convert_channel(uint32_t input, uint16_t cycles, uint8_t gain, bool scale) {
    if (input > UINT16_MAX) {
        input = UINT16_MAX;
    }

    // Linear approximation of the optical signal at the selected exposure.
    // uint64_t keeps multiplication safe for every supported setting.
    uint64_t counts = input;
    if (scale) {
        counts = ((uint64_t)input * cycles * gain + REFERENCE_EXPOSURE / 2u) / REFERENCE_EXPOSURE;
    }

    uint32_t limit = (uint32_t)cycles * 1024u;
    if (limit > UINT16_MAX) {
        limit = UINT16_MAX;
    }
    if (counts > limit) {
        counts = limit;
    }

    return (uint16_t)counts;
}

static void publish_measurement(chip_state_t *chip) {
    const bool scale = attr_read(chip->attr_scale) != 0;
    const uint16_t cycles = chip->active_cycles;
    const uint8_t gain = chip->active_gain;
    const uint16_t c = convert_channel(attr_read(chip->attr_clear), cycles, gain, scale);
    const uint16_t r = convert_channel(attr_read(chip->attr_red), cycles, gain, scale);
    const uint16_t g = convert_channel(attr_read(chip->attr_green), cycles, gain, scale);
    const uint16_t b = convert_channel(attr_read(chip->attr_blue), cycles, gain, scale);

    // All four channels become available together after integration.
    set_register16(chip, REG_CDATAL, c);
    set_register16(chip, REG_RDATAL, r);
    set_register16(chip, REG_GDATAL, g);
    set_register16(chip, REG_BDATAL, b);

    chip->regs[REG_STATUS] |= STATUS_AVALID;
    evaluate_interrupt(chip, c);
}

static void begin_integration(chip_state_t *chip) {
    chip->active_cycles = integration_cycles(chip);
    chip->active_gain = gain_values[chip->regs[REG_CONTROL] & 0x03];

    chip->phase = PHASE_INTEGRATE;
    timer_start(chip->measurement_timer, (uint32_t)chip->active_cycles * STEP_US, false);
}

static void start_cycle(chip_state_t *chip) {
    if (!adc_enabled(chip)) {
        chip->phase = PHASE_IDLE;
        return;
    }

    if (chip->regs[REG_ENABLE] & ENABLE_WEN) {
        chip->phase = PHASE_WAIT;
        timer_start(chip->measurement_timer, wait_time_us(chip), false);
    } 
    else {
        begin_integration(chip);
    }
}

static void start_when_ready(chip_state_t *chip) {
    const uint64_t now = get_sim_nanos();
    if (now < chip->ready_at_ns) {
        const uint64_t remaining = chip->ready_at_ns - now;
        chip->phase = PHASE_WARMUP;
        timer_start_ns(chip->measurement_timer, remaining, false);
    } 
    else {
        start_cycle(chip);
    }
}

static void on_measurement_timer(void *user_data) {
    chip_state_t *chip = user_data;
    if (!adc_enabled(chip)) {
        chip->phase = PHASE_IDLE;
        return;
    }

    switch (chip->phase) {
        case PHASE_WARMUP:
            start_cycle(chip);
            break;
        case PHASE_WAIT:
            begin_integration(chip);
            break;
        case PHASE_INTEGRATE:
            publish_measurement(chip);
            start_cycle(chip);
            break;
        case PHASE_IDLE:
        default:
            break;
    }
}

static void write_enable(chip_state_t *chip, uint8_t value) {
    const bool was_enabled = adc_enabled(chip);
    const bool was_powered = (chip->regs[REG_ENABLE] & ENABLE_PON) != 0;

    chip->regs[REG_ENABLE] = value & 0x1B;
    const bool is_powered = (chip->regs[REG_ENABLE] & ENABLE_PON) != 0;

    if (!was_powered && is_powered) {
        chip->ready_at_ns = get_sim_nanos() + WARMUP_NS;
    }

    if (!adc_enabled(chip)) {
        timer_stop(chip->measurement_timer);
        chip->phase = PHASE_IDLE;
        chip->regs[REG_STATUS] &= (uint8_t)~STATUS_AVALID;
        chip->outside_count = 0;
    } 
    else if (!was_enabled) {
        start_when_ready(chip);
    }

    update_interrupt_pin(chip);
}

/* Read-only and reserved registers cannot be overwritten by I2C. */
static void write_register(chip_state_t *chip, uint8_t reg, uint8_t data) {
    switch (reg) {
        case REG_ENABLE:
            write_enable(chip, data);
            break;

        case REG_ATIME: case REG_WTIME:
            chip->regs[reg] = data;
            break;

        case REG_AILTL: case REG_AILTH: case REG_AIHTL: case REG_AIHTH:
            chip->regs[reg] = data;
            chip->outside_count = 0;
            break;

        case REG_PERS:
            chip->regs[reg] = data & 0x0F;
            chip->outside_count = 0;
            break;

        case REG_CONFIG:
            chip->regs[reg] = data & CONFIG_WLONG;
            break;

        case REG_CONTROL:
            chip->regs[reg] = data & 0x03;
            break;

        default:
            break;
    }
}

static bool is_channel_low(uint8_t reg) {
    return reg >= REG_CDATAL && reg <= REG_BDATAL && (reg & 1u) == 0;
}

static bool on_i2c_connect(void *user_data, uint32_t address, bool read) {
    chip_state_t *chip = user_data;
    if (address != TCS34725_ADDRESS) {
        return false;
    }

    if (read) {
        // Coherent RGBC block for the entire read transaction.
        memcpy(chip->read_data, chip->regs + REG_CDATAL, sizeof(chip->read_data));

        // Adafruit read16() uses 0x80 | channel-low address, so
        // support little-endian channel words in repeated-byte mode.
        chip->word_compat = chip->protocol == PROTOCOL_REPEAT && is_channel_low(chip->pointer);
        chip->word_start = chip->pointer;
    } 
    else {
        chip->first_write = true;
        chip->special_command = false;
        chip->word_compat = false;
    }

    return true;
}

static uint8_t on_i2c_read(void *user_data) {
    chip_state_t *chip = user_data;
    const uint8_t reg = chip->pointer;
    const uint8_t value = 
        reg >= REG_CDATAL && reg <= REG_BDATAL + 1
            ? chip->read_data[reg - REG_CDATAL]
            : chip->regs[reg];

    if (chip->protocol == PROTOCOL_AUTO_INCREMENT) {
        chip->pointer = (reg + 1) & 0x1F;
    } 
    else if (chip->word_compat) {
        chip->pointer = reg == chip->word_start ? reg + 1 : chip->word_start;
    }
    return value;
}

static bool on_i2c_write(void *user_data, uint8_t data) {
    chip_state_t *chip = user_data;

    if (chip->first_write) {
        chip->first_write = false;
        if (data & 0x80) {
            const uint8_t type = (data >> 5) & 0x03;
            const uint8_t address = data & 0x1F;

            if (type == 3) {
                chip->special_command = true;
                if (data == 0xE6) {
                    clear_interrupt(chip);
                    return true;
                }
                return false; // Unsupported special command.
            }

            if (type == 2) {
                chip->special_command = true;
                return false; // Reserved protocol.
            }

            chip->protocol = type == 1 ? PROTOCOL_AUTO_INCREMENT : PROTOCOL_REPEAT;
            chip->pointer = address;
            return true;
        }
        // With command bit clear, use the last selected address.
    }

    if (chip->special_command) {
        return false;
    }

    write_register(chip, chip->pointer, data);
    if (chip->protocol == PROTOCOL_AUTO_INCREMENT) {
        chip->pointer = (chip->pointer + 1) & 0x1F;
    }
    return true;
}

void chip_init(void) {
    chip_state_t *chip = calloc(1, sizeof(*chip));
    if (!chip) {
        return;
    }

    chip->attr_red   = attr_init("red", 210);
    chip->attr_green = attr_init("green", 100);
    chip->attr_blue  = attr_init("blue", 35);
    chip->attr_clear = attr_init("clear", 400);
    chip->attr_scale = attr_init("scaleByExposure", 1);

    // Power-on register defaults, including zeroed RGBC data.
    chip->regs[REG_ID] = TCS34725_ID;
    chip->regs[REG_ATIME] = 0xFF;
    chip->regs[REG_WTIME] = 0xFF;

    // Power pins are present for wiring; supply voltage is not simulated.
    pin_init("VCC", INPUT);
    pin_init("GND", INPUT);
    chip->interrupt_pin = pin_init("INT", INPUT);

    timer_config_t timer_config = {
        .callback = on_measurement_timer,
        .user_data = chip
    };

    chip->measurement_timer = timer_init(&timer_config);

    i2c_config_t i2c_config = {
        .address = TCS34725_ADDRESS,
        .sda = pin_init("SDA", INPUT_PULLUP),
        .scl = pin_init("SCL", INPUT_PULLUP),
        .connect = on_i2c_connect,
        .read = on_i2c_read,
        .write = on_i2c_write,
        .user_data = chip
    };
    
    i2c_init(&i2c_config);
}
