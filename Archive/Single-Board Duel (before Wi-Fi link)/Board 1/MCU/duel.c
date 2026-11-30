// duel.c
// Single-board cowboy duel. See duel.h.
//
// Output goes through printf, which main.c's _write sends over the debug
// probe with ITM_SendChar (E155 "printf without UART" tutorial). It shows up
// while running in debug mode. Nothing is printed between DRAW and the end
// of the round, so printing can't delay the timing.
//
// Times come from the 1 ms SysTick count, so they are accurate to about
// 1-2 ms (the main loop also spends ~1.3 ms per IMU read).
//
// LCD (lcd_ui.c) screens follow the round:
//   idle        "I <3 Laser Tag" / "SW3 = new duel"
//   intro       "Round N"        / "Get ready..."
//   wait        "Round N"        / "Steady..."
//   DRAW        "** DRAW! **"    / "FIRE!"
//   hit         hit animation, then "Shot N ms" / "Hit N ms"
//   misfire     "MISFIRE!" flash, then "MISFIRE" / reason
//   miss        "MISS" / "Shot N ms";  no shot: "Too slow!" / "No shot fired"
// The DRAW screen is drawn right as DRAW plays (about 10 ms, far less than
// any human reaction), and nothing is drawn between the shot and the hit,
// so the LCD doesn't change the measured times.

#include <stdio.h>
#include <stdlib.h>
#include "duel.h"
#include "audio.h"
#include "fpga.h"
#include "imu.h"
#include "lcd_ui.h"
#include "STM32L432KC_GPIO.h"
#include "draw_sound.h"
#include "wahwah_sound.h"
#include "shot_sound.h"
#include "hit_sound.h"

#if DRAW_SOUND_RATE != AUDIO_SAMPLE_RATE || WAHWAH_SOUND_RATE != AUDIO_SAMPLE_RATE
#error "draw/wahwah sound sample rate doesn't match AUDIO_SAMPLE_RATE (8000 Hz)"
#endif
#if HIT_SOUND_RATE != AUDIO_SAMPLE_RATE || SHOT_SOUND_RATE != AUDIO_SAMPLE_RATE
#error "hit/shot sound sample rate doesn't match AUDIO_SAMPLE_RATE (8000 Hz)"
#endif

typedef enum {
    ST_IDLE,     // waiting for SW3
    ST_INTRO,    // "wahwah" playing
    ST_WAIT,     // random silence before DRAW
    ST_DRAWN,    // DRAW played, waiting for the shot
    ST_SHOT      // shot fired, waiting for the hit
} duel_state_t;

typedef enum { MIS_EARLY, MIS_SWING, MIS_AIM } misfire_t;

static duel_state_t state = ST_IDLE;
static uint32_t round_no   = 0;
static uint32_t t_phase    = 0;    // when the intro / wait started
static uint32_t wait_ms    = 0;    // this round's random wait
static uint32_t t_draw     = 0;
static uint32_t t_fire     = 0;
static int32_t  max_swing  = 0;    // biggest swing before DRAW (tenths)
static int32_t  shot_elev  = 0, shot_yaw = 0;
static int      hit_sound_pending = 0;
static uint32_t rng = 1;

static int      btn_stable = 1, btn_last = 1;
static uint32_t btn_changed_ms = 0;

///////////////////////////////////////////////////////////////////////////////
// Helpers
///////////////////////////////////////////////////////////////////////////////

static uint32_t rand32(void) {          // xorshift32
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

// SW3 with a 30 ms debounce. Returns 1 once per press.
static int startPressed(uint32_t now) {
    int b = digitalRead(DUEL_START_BTN);
    if (b != btn_last) {
        btn_last = b;
        btn_changed_ms = now;
    } else if (b != btn_stable && (now - btn_changed_ms) >= 30) {
        btn_stable = b;
        return !b;                      // active low
    }
    return 0;
}

// Prints e.g. "+12.5" from 125 tenths.
static void printTenths(int32_t t) {
    long a = labs((long)t);
    printf("%c%ld.%ld", (t < 0) ? '-' : '+', a / 10, a % 10);
}

// Prints e.g. "52.3" from 523 tenths (for sizes, which have no sign).
static void printSizeTenths(int32_t t) {
    printf("%ld.%ld", (long)t / 10, (long)t % 10);
}

static void printSwing(void) {
    if (!imuPresent()) return;
    printf("  Biggest swing before DRAW: ");
    printSizeTenths(max_swing);
    printf(" deg in %d ms (misfire above %d)\n",
           IMU_SWING_WINDOW_MS, DUEL_SWING_DEG);
}

static void endRound(void) {
    state = ST_IDLE;
    printf("Press SW3 for the next round.\n\n");
}

// "Round 3" for the LCD's first line
static void roundLine(char *buf, int size) {
    snprintf(buf, size, "Round %lu", (unsigned long)round_no);
}

// "Shot 344 ms" style LCD line
static void msLine(char *buf, int size, const char *label, uint32_t ms) {
    snprintf(buf, size, "%s %lu ms", label, (unsigned long)ms);
}

static void misfire(uint32_t now, misfire_t why) {
    const char *reason;
    switch (why) {
    case MIS_SWING: reason = "Swung too much"; break;
    case MIS_AIM:   reason = (shot_elev > 0) ? "Aimed too high" : "Aimed too low"; break;
    case MIS_EARLY:
    default:        reason = "Fired too early"; break;
    }
    lcdUiSetRest("MISFIRE", reason);
    lcdUiAlert(now, "!! MISFIRE !!");

    audioTestTone(400);                 // buzz; also stops any sound playing
    printf("Round %lu: MISFIRE - ", (unsigned long)round_no);
    switch (why) {
    case MIS_SWING:
        printf("swung ");
        printSizeTenths(imuSwingTenths());
        printf(" deg before DRAW\n");
        break;
    case MIS_AIM:
        printf("aimed too %s: elevation ", (shot_elev > 0) ? "high" : "low");
        printTenths(shot_elev);
        printf(" deg (allowed %d to %d)\n", DUEL_AIM_MIN_DEG, DUEL_AIM_MAX_DEG);
        printf("  DRAW -> shot %lu ms\n", (unsigned long)(t_fire - t_draw));
        break;
    case MIS_EARLY:
    default:
        if (state == ST_INTRO) {
            printf("fired during the intro\n");
        } else {
            printf("fired %lu ms before DRAW\n",
                   (unsigned long)(wait_ms - (now - t_phase)));
        }
        break;
    }
    printSwing();
    endRound();
}

static void startRound(uint32_t now) {
    round_no++;
    rng ^= DWT->CYCCNT ^ (now * 2654435761u);   // human timing -> random
    if (rng == 0) rng = 1;
    wait_ms = DUEL_WAIT_MIN_MS
            + rand32() % (DUEL_WAIT_MAX_MS - DUEL_WAIT_MIN_MS + 1);

    printf("Round %lu: get ready... (no big swings until DRAW)\n",
           (unsigned long)round_no);

    (void)fpgaFirePending();            // drop anything from before the round
    (void)fpgaHitPending();
    hit_sound_pending = 0;
    imuSwingReset();                    // pressing SW3 doesn't count
    max_swing = 0;

    char line[LCD_UI_LINE];
    roundLine(line, sizeof line);
    lcdUiShow(line, "Get ready...");

    audioPlay(wahwah_sound, WAHWAH_SOUND_LENGTH);
    t_phase = now;
    state = ST_INTRO;
}

static void printResult(int hit, uint32_t t_hit) {
    printf("Round %lu: DRAW -> shot %lu ms", (unsigned long)round_no,
           (unsigned long)(t_fire - t_draw));
    if (hit) {
        printf(", DRAW -> hit %lu ms\n", (unsigned long)(t_hit - t_draw));
    } else {
        printf(", no hit within %d ms (MISS)\n", DUEL_HIT_TIMEOUT_MS);

        // Which half failed? The FPGA keeps the shooter ID of the last good
        // packet it decoded (status bits 3:0, cleared only by an FPGA reset).
        uint8_t id = fpgaReadStatus() & FPGA_STATUS_ID;
        if (id == PLAYER1_ID || id == PLAYER2_ID) {
            printf("  FPGA has decoded a packet from player %d since its last "
                   "reset, so IR reception works.\n"
                   "  Check SW6 switch 1 ON (test mode) and SW7 switch 4 ON "
                   "(HIT line P27 -> PA6).\n", (id == PLAYER1_ID) ? 1 : 2);
        } else {
            printf("  FPGA has not decoded any packet since its last reset: "
                   "the IR isn't reaching the receiver.\n"
                   "  Check the aim/distance, the TSOP4838 wiring to P19, and "
                   "that the IR LED flashes (phone camera).\n");
        }
    }

    if (imuPresent()) {
        printf("  Aim: elevation ");
        printTenths(shot_elev);
        printf(" deg (allowed %d to %d), turned ", DUEL_AIM_MIN_DEG, DUEL_AIM_MAX_DEG);
        printTenths(shot_yaw);
        printf(" deg since DRAW\n");
        printSwing();
    } else {
        printf("  Aim: no IMU\n");
    }
}

///////////////////////////////////////////////////////////////////////////////
// Public functions
///////////////////////////////////////////////////////////////////////////////

void duelInit(int imu_ok) {
    pinMode(DUEL_START_BTN, GPIO_INPUT);
    pinResistor(DUEL_START_BTN, GPIO_PULL_UP);

    // Stay armed the whole time: presses before DRAW must reach the MCU so
    // they can be called misfires. The motion checks are done here, not by
    // disarming the FPGA.
    fpgaSetMotionLock(0);
    fpgaSetArmed(1);

    printf("\nCowboy duel (single board). SW6 switch 1 ON so your own shot "
           "counts as a hit.\n");
    printf("IMU: %s\n", imu_ok ? "found"
                               : "NOT found (no swing or aim misfires, no angles)");
    printf("Press SW3 to start a round.\n\n");

    lcdUiShow("I <3 Laser Tag", "SW3 = new duel");
}

void duelService(uint32_t now) {
    int fired = fpgaFirePending();      // reading clears them; events that
    int hit   = fpgaHitPending();       // don't matter in a state are dropped

    if (hit_sound_pending && !audioBusy()) {
        hit_sound_pending = 0;
        audioPlay(hit_sound, HIT_SOUND_LENGTH);
    }

    switch (state) {
    case ST_IDLE:
        if (startPressed(now)) startRound(now);
        break;

    case ST_INTRO:
    case ST_WAIT:
        if (fired) { misfire(now, MIS_EARLY); break; }

        if (imuPresent()) {
            int32_t swing = imuSwingTenths();
            if (swing > max_swing) max_swing = swing;
            if (swing > DUEL_SWING_DEG * 10) { misfire(now, MIS_SWING); break; }
        }

        if (state == ST_INTRO) {
            if (!audioBusy()) {         // intro finished: start the wait
                state = ST_WAIT;
                char line[LCD_UI_LINE];
                roundLine(line, sizeof line);
                lcdUiShow(line, "Steady...");
                t_phase = now;          // after the LCD write: wait is exact
            }
        } else if ((now - t_phase) >= wait_ms) {
            audioPlay(draw_sound, DRAW_SOUND_LENGTH);
            t_draw = now;
            imuYawZero();
            state = ST_DRAWN;
            lcdUiShow("** DRAW! **", "FIRE!");
        }
        break;

    case ST_DRAWN:
        if (fired) {
            t_fire = now;
            shot_elev = imuElevationTenths();
            shot_yaw  = imuYawTenths();
            if (imuPresent() && (shot_elev < DUEL_AIM_MIN_DEG * 10 ||
                                 shot_elev > DUEL_AIM_MAX_DEG * 10)) {
                misfire(now, MIS_AIM);  // its IR hit is ignored (round over)
                break;
            }
            audioPlay(shot_sound, SHOT_SOUND_LENGTH);
            state = ST_SHOT;
        } else if ((now - t_draw) >= DUEL_SHOT_TIMEOUT_MS) {
            printf("Round %lu: no shot within %d ms of DRAW\n",
                   (unsigned long)round_no, DUEL_SHOT_TIMEOUT_MS);
            printSwing();
            lcdUiShow("Too slow!", "No shot fired");
            endRound();
        }
        break;

    case ST_SHOT:
        if (hit) {
            // Let the "pew" finish, then play the hit sound
            if (audioBusy()) hit_sound_pending = 1;
            else             audioPlay(hit_sound, HIT_SOUND_LENGTH);
            printResult(1, now);

            char l1[LCD_UI_LINE], l2[LCD_UI_LINE];
            msLine(l1, sizeof l1, "Shot", t_fire - t_draw);
            msLine(l2, sizeof l2, "Hit",  now - t_draw);
            lcdUiSetRest(l1, l2);       // shown after the hit animation
            lcdUiHit(now);
            endRound();
        } else if ((now - t_fire) >= DUEL_HIT_TIMEOUT_MS) {
            printResult(0, 0);

            char l2[LCD_UI_LINE];
            msLine(l2, sizeof l2, "Shot", t_fire - t_draw);
            lcdUiShow("MISS", l2);
            endRound();
        }
        break;
    }
}
