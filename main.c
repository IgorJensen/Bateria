#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "em_device.h"
#include "led.h"
#include "lcd.h"
#include "pwm.h"
#include "clock_efm32gg2.h"
#include "gpio.h"
#include "button.h"

#include "kick.h"
#include "kick2.h"
#include "snare.h"
#include "hihat.h"
#include "crash.h"

// --- Configurações ---
#define PWM_MAX 1023
#define SAMPLE_RATE 44100
#define SYSTEM_CLOCK 48000000
#define CURRENT_SOUNDS_MAX 8

enum {
    bKICK  = 0x01,
    bKICK2 = 0x02,
    bSNARE = 0x04,
    bHIHAT = 0x08,
    bCRASH = 0x10
};

typedef struct {
    uint32_t tick;
    const int16_t *sound;
    uint32_t length;
} CurrentSound_t;

typedef struct {
    const uint8_t *pattern;
    uint32_t length;
    const char *name;
    uint32_t bpm;
} Rhythm_t;

// --- Ritmos ---
const uint8_t rhythm1[] = { bKICK, bKICK, 0, bHIHAT, 0, bKICK, 0, bCRASH,0 };
const uint8_t rhythm2[] = { bKICK,bCRASH,0,  bKICK, bHIHAT,0 };
const uint8_t rhythm3[] = { 0, bKICK, bKICK, bCRASH, bKICK, bKICK, bHIHAT,0 };

const Rhythm_t rhythms[] = {
    { rhythm1, sizeof(rhythm1)/sizeof(rhythm1[0]), "ROCK   ", 140 },
    { rhythm2, sizeof(rhythm2)/sizeof(rhythm2[0]), "ROCK2  ", 190 },
    { rhythm3, sizeof(rhythm3)/sizeof(rhythm3[0]), "ROCK3  ", 230 }
};

//variaveis globais
static CurrentSound_t current_sounds[CURRENT_SOUNDS_MAX];
static uint8_t current_rhythm = 0;
static uint32_t rhythm_index = 0;
static uint32_t samples_per_beat = 0;
static uint32_t samples_until_next_beat = 1; // primeira batida imediata
static char lcd_buffer[16];

// pwm
#define LED_PWM_FREQ 1000
#define BUTTON_PORT GPIOC
#define BUTTON_PIN_MASK (1 << 6)
#define AUDIO_TIMER TIMER2
#define AUDIO_CHANNEL 2


void setup_led_pwm(void) {
    PWM_Init(TIMER1, PWM_LOC0, PWM_PARAMS_CH0_ENABLEPIN);
    PWM_ConfigTimer(TIMER1, 0, SYSTEM_CLOCK / LED_PWM_FREQ);
    PWM_Write(TIMER1, 0, 0);
    PWM_Start(TIMER1);
}

void setup_audio_pwm(void) {
    PWM_Init(AUDIO_TIMER, PWM_LOC1, PWM_PARAMS_CH2_ENABLEPIN);
    PWM_ConfigTimer(AUDIO_TIMER, 1, SYSTEM_CLOCK / SAMPLE_RATE);
    PWM_Write(AUDIO_TIMER, AUDIO_CHANNEL, PWM_MAX/2);
    PWM_Start(AUDIO_TIMER);
}


static inline uint16_t normalize_sample(int32_t sample) {
    const float volume = 0.7f;
    if (sample > 32767) sample = 32767;
    if (sample < -32768) sample = -32768;
    int32_t temp = sample * volume;
    return (PWM_MAX/2) + (temp * (PWM_MAX/2) / 32768);
}

// --- get cnhl ---
uint8_t get_free_channel(void) {
    for (uint8_t i = 0; i < CURRENT_SOUNDS_MAX; i++) {
        if (!current_sounds[i].sound) return i;
    }
    return CURRENT_SOUNDS_MAX;
}

void trigger_sound(uint8_t flag) {
    uint8_t channel;
    if (flag & bKICK && (channel = get_free_channel()) < CURRENT_SOUNDS_MAX) {
        current_sounds[channel].tick = 0;
        current_sounds[channel].sound = KICK;
        current_sounds[channel].length = KICK_SIZE;
    }
    if (flag & bKICK2 && (channel = get_free_channel()) < CURRENT_SOUNDS_MAX) {
        current_sounds[channel].tick = 0;
        current_sounds[channel].sound = KICK2;
        current_sounds[channel].length = KICK_SIZE2;
    }
    if (flag & bSNARE && (channel = get_free_channel()) < CURRENT_SOUNDS_MAX) {
        current_sounds[channel].tick = 0;
        current_sounds[channel].sound = SNARE;
        current_sounds[channel].length = SNARE_SIZE;
    }
    if (flag & bHIHAT && (channel = get_free_channel()) < CURRENT_SOUNDS_MAX) {
        current_sounds[channel].tick = 0;
        current_sounds[channel].sound = HIHAT;
        current_sounds[channel].length = HIHAT_SIZE;
    }
    if (flag & bCRASH && (channel = get_free_channel()) < CURRENT_SOUNDS_MAX) {
        current_sounds[channel].tick = 0;
        current_sounds[channel].sound = CRASH;
        current_sounds[channel].length = CRASH_SIZE;
    }
}


void SysTick_Handler(void) {
    int32_t mixed = 0;

    // Batida
    if (--samples_until_next_beat == 0) {
        samples_until_next_beat = samples_per_beat;

        uint8_t flag = rhythms[current_rhythm].pattern[rhythm_index];
        if (flag) trigger_sound(flag);

        rhythm_index++;
        if (rhythm_index >= rhythms[current_rhythm].length)
            rhythm_index = 0;
    }

    // Mistura sons ativos
    for (uint8_t i = 0; i < CURRENT_SOUNDS_MAX; i++) {
        if (current_sounds[i].sound) {
            mixed += current_sounds[i].sound[current_sounds[i].tick++];
            if (current_sounds[i].tick >= current_sounds[i].length) {
                current_sounds[i].sound = NULL;
                current_sounds[i].tick = 0;
                current_sounds[i].length = 0;
            }
        }
    }

    PWM_Write(AUDIO_TIMER, AUDIO_CHANNEL, normalize_sample(mixed));
    PWM_Write(TIMER1, 0, (abs(mixed) * PWM_MAX) / 32768);
}

// funcao do botao
void buttoncallback(uint32_t v) {
    uint32_t b = Button_ReadReleased();
    if (b & BUTTON1) {
        
    }
    if (b & BUTTON2) {
        current_rhythm = (current_rhythm + 1) % (sizeof(rhythms)/sizeof(rhythms[0]));
        rhythm_index = 0;
        samples_per_beat = SAMPLE_RATE * 60 / rhythms[current_rhythm].bpm;
        snprintf(lcd_buffer, sizeof(lcd_buffer), "%s %lu", rhythms[current_rhythm].name, rhythms[current_rhythm].bpm);
        LCD_WriteString(lcd_buffer);
    }
}

int main(void) {
    (void)SystemCoreClockSet(CLOCK_HFXO, 1, 1);

    LED_Init(LED2);
    LCD_Init();
    GPIO_Init(BUTTON_PORT, BUTTON_PIN_MASK, 0);
    Button_Init(BUTTON1 | BUTTON2);
    Button_SetCallback(buttoncallback);

    setup_led_pwm();
    setup_audio_pwm();

    rhythm_index = 0;
    samples_per_beat = SAMPLE_RATE * 60 / rhythms[current_rhythm].bpm; //bpm
    samples_until_next_beat = 1; 

    snprintf(lcd_buffer, sizeof(lcd_buffer), "%s %lu", rhythms[current_rhythm].name, rhythms[current_rhythm].bpm);
    LCD_WriteString(lcd_buffer);

    SysTick_Config(SYSTEM_CLOCK / SAMPLE_RATE);
    __enable_irq();

    while (1) { __WFI(); }
}
