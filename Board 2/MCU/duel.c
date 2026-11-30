// duel.c
// Cowboy duel: the two-board Wi-Fi version (DUEL_LINKED 1, at the bottom of
// this file) and the original single-board test (DUEL_LINKED 0). See duel.h.
//
// Output goes through printf, which main.c's _write sends over the debug
// probe with ITM_SendChar (E155 "printf without UART" tutorial). It shows up
// while running in debug mode. Nothing is printed between DRAW and the end
// of the round, so printing can't delay the timing.
//
// Times come from the 1 ms SysTick count, so they are accurate to about
// 1-2 ms (the main loop also spends ~1.3 ms per IMU read).
//
// LCD (lcd_ui.c) screens of the single-board test (the two-board version's
// are listed above its code):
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
#include "lcd.h"
#include "lcd_ui.h"
#include "web.h"
#include "STM32L432KC_GPIO.h"
#include "STM32L432KC_RCC.h"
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
    ST_SHOT,     // shot fired, waiting for the hit
    ST_RESULT    // two-board only: result shown, still listening for the
                 // other board's LOST for DUEL_RESULT_WINDOW_MS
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

#if !DUEL_LINKED
static void endRound(void) {
    state = ST_IDLE;
    printf("Press SW3 for the next round.\n\n");
}
#endif

// "Round 3" for the LCD's first line
static void roundLine(char *buf, int size) {
    snprintf(buf, size, "Round %lu", (unsigned long)round_no);
}

// "Shot 344 ms" style LCD line
static void msLine(char *buf, int size, const char *label, uint32_t ms) {
    snprintf(buf, size, "%s %lu ms", label, (unsigned long)ms);
}

#if !DUEL_LINKED
///////////////////////////////////////////////////////////////////////////////
// Single-board test duel (DUEL_LINKED 0), unchanged
///////////////////////////////////////////////////////////////////////////////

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

    default:
        break;
    }
}

// The web page and the link exist only in the two-board version. These let
// the single-board test build with the same web.c.
void duelWebStart(uint32_t now) {
    if (state == ST_IDLE) startRound(now);
}

void duelLinkLine(const char *msg, uint32_t now) {
    (void)msg;
    (void)now;
}

void duelStatusLine(char *buf, int size, uint32_t now) {
    (void)now;
    int phase = (state == ST_IDLE) ? 0
              : (state == ST_INTRO || state == ST_WAIT) ? 1 : 2;
    snprintf(buf, size, "DL,%d,0,0,0,1,0,%lu", phase, (unsigned long)round_no);
}

#else
///////////////////////////////////////////////////////////////////////////////
// Two-board duel over Wi-Fi (DUEL_LINKED 1)
//
// Messages to and from the other board. web.c adds and strips the "#LT:"
// prefix, and the ESP clicks (ESP8266/lasertag_link) carry them over Wi-Fi.
//   START,<wait_ms>  leader -> other board: start a round with this wait
//   ACK,<wait_ms>    other board -> leader: got it, started
//   LOST,<reason>    the sender lost this round (WHY_ codes below); sent
//                    LOST_SENDS times, since one Wi-Fi message can get lost
//   LINK,<0|1>       from this board's own ESP: the two ESPs are connected
//
// LCD screens:
//   idle       "Cowboy Duel  P1" / "Start on phone" (or "Waiting for P2")
//   intro      "Round N"         / "Get ready..."
//   wait       "Round N"         / "Steady..."
//   DRAW       "** DRAW! **"     / "FIRE!"
//   win        "** YOU WIN! **" flash, then "YOU WIN!" / "Shot 312 ms"
//              (or why the other player lost, e.g. "P2 fired early")
//   lose       hit animation or "!! MISFIRE !!" flash, then
//              "YOU LOSE" / "Hit at 340 ms" (or the reason)
//   no winner  "NO WINNER" / "Both missed" or "Both lost"
//   no link    "No link to P2" / "Check Wi-Fi"
///////////////////////////////////////////////////////////////////////////////

#include <string.h>

typedef enum {
    RES_NONE, RES_WIN, RES_LOSE, RES_NO_WINNER, RES_NO_LINK
} result_t;

// Why a board lost (also the number sent in LOST)
enum { WHY_NONE, WHY_HIT, WHY_EARLY, WHY_SWING, WHY_AIM, WHY_SLOW };

#define LOST_SENDS        3
#define LOST_SEND_GAP_MS 50

static int      player      = 1;         // this board: 1 or 2 (from the FPGA)
static int      link_up     = 0;         // the two ESPs are connected
static int      leader      = 0;         // this board started the round
static int      acked       = 0;         // leader: the other board answered
static int      start_tries = 0;
static uint32_t t_start_sent = 0;
static uint32_t start_wait   = 0;        // the wait in the last START sent
static result_t result      = RES_NONE;
static int      my_why      = WHY_NONE;  // why this board lost
static int      other_why   = WHY_NONE;  // why the other board lost
static int      shot_fired  = 0;
static int      lost_left   = 0;         // LOST copies still to send
static uint32_t t_lost_sent = 0;
static uint32_t t_result    = 0;

static int otherPlayer(void) {
    return (player == 1) ? 2 : 1;
}

// "P2 fired early" style text for the winner's LCD (up to 16 characters)
static const char *otherWhyText(int why) {
    switch (why) {
    case WHY_HIT:   return "got hit";
    case WHY_EARLY: return "fired early";
    case WHY_SWING: return "swung early";
    case WHY_AIM:   return "aimed badly";
    case WHY_SLOW:  return "too slow";
    default:        return "lost";
    }
}

// The loser's second LCD line
static const char *myWhyText(int why) {
    switch (why) {
    case WHY_EARLY: return "Fired too early";
    case WHY_SWING: return "Swung too early";
    case WHY_AIM:   return (shot_elev > 0) ? "Aimed too high" : "Aimed too low";
    case WHY_SLOW:  return "No shot fired";
    default:        return "";
    }
}

static void sendMsg(const char *type, uint32_t value) {
    char msg[24];
    snprintf(msg, sizeof msg, "%s,%lu", type, (unsigned long)value);
    linkSend(msg);
}

static void showIdle(void) {
    char l1[LCD_UI_LINE], l2[LCD_UI_LINE];
    snprintf(l1, sizeof l1, "Cowboy Duel  P%d", player);
    if (link_up) snprintf(l2, sizeof l2, "Start on phone");
    else         snprintf(l2, sizeof l2, "Waiting for P%d", otherPlayer());
    lcdUiShow(l1, l2);
}

static uint32_t randomWait(uint32_t now) {
    rng ^= DWT->CYCCNT ^ (now * 2654435761u);   // human timing -> random
    if (rng == 0) rng = 1;
    return DUEL_WAIT_MIN_MS + rand32() % (DUEL_WAIT_MAX_MS - DUEL_WAIT_MIN_MS + 1);
}

// Starts the intro. Both boards call this: the leader right after sending
// START, the other board right after answering ACK.
static void beginRound(uint32_t now, uint32_t wait) {
    round_no++;
    wait_ms     = wait;
    result      = RES_NONE;
    my_why      = WHY_NONE;
    other_why   = WHY_NONE;
    shot_fired  = 0;
    lost_left   = 0;
    hit_sound_pending = 0;
    (void)fpgaFirePending();            // drop anything from before the round
    (void)fpgaHitPending();
    imuSwingReset();
    max_swing = 0;
    fpgaSetArmed(1);                    // presses before DRAW must reach us
                                        // so they can be called misfires

    printf("Round %lu (%s, wait %lu ms): get ready...\n",
           (unsigned long)round_no, leader ? "leader" : "follower",
           (unsigned long)wait);

    char line[LCD_UI_LINE];
    roundLine(line, sizeof line);
    lcdUiShow(line, "Get ready...");

    audioPlay(wahwah_sound, WAHWAH_SOUND_LENGTH);
    t_phase = now;
    state = ST_INTRO;
}

static void sendStart(uint32_t now) {
    start_wait = randomWait(now);
    sendMsg("START", start_wait);
    t_start_sent = now;
}

static void leaderStart(uint32_t now) {
    leader      = 1;
    acked       = 0;
    start_tries = 1;
    sendStart(now);
    beginRound(now, start_wait);
}

static void enterResult(uint32_t now, result_t r) {
    result   = r;
    t_result = now;
    state    = ST_RESULT;
    fpgaSetArmed(0);                    // one shot per round
}

static void win(uint32_t now) {
    int before_draw = (state == ST_INTRO || state == ST_WAIT);
    enterResult(now, RES_WIN);
    if (before_draw) audioTestTone(1);  // stop the intro

    char l2[LCD_UI_LINE];
    if (other_why == WHY_HIT && shot_fired) {
        msLine(l2, sizeof l2, "Shot", t_fire - t_draw);
    } else {
        snprintf(l2, sizeof l2, "P%d %s", otherPlayer(), otherWhyText(other_why));
    }
    lcdUiSetRest("YOU WIN!", l2);
    lcdUiAlert(now, "** YOU WIN! **");

    printf("Round %lu: YOU WIN - player %d %s", (unsigned long)round_no,
           otherPlayer(), otherWhyText(other_why));
    if (shot_fired) printf(", your shot %lu ms after DRAW", (unsigned long)(t_fire - t_draw));
    printf("\n");
}

static void lose(uint32_t now, int why) {
    my_why = why;
    sendMsg("LOST", (uint32_t)why);     // first copy right away
    lost_left   = LOST_SENDS - 1;
    t_lost_sent = now;
    enterResult(now, RES_LOSE);

    if (why == WHY_HIT) {
        char l2[LCD_UI_LINE];
        msLine(l2, sizeof l2, "Hit at", now - t_draw);
        lcdUiSetRest("YOU LOSE", l2);
        lcdUiHit(now);
        // Let the "pew" finish, then play the hit sound
        if (audioBusy()) hit_sound_pending = 1;
        else             audioPlay(hit_sound, HIT_SOUND_LENGTH);
        printf("Round %lu: YOU LOSE - hit %lu ms after DRAW\n",
               (unsigned long)round_no, (unsigned long)(now - t_draw));
    } else {
        lcdUiSetRest("YOU LOSE", myWhyText(why));
        lcdUiAlert(now, (why == WHY_SLOW) ? "Too slow!" : "!! MISFIRE !!");
        audioTestTone(400);             // buzz; also stops any sound playing
        printf("Round %lu: YOU LOSE - %s\n", (unsigned long)round_no, myWhyText(why));
        if (why == WHY_SWING || why == WHY_EARLY) printSwing();
    }
}

static void noWinner(uint32_t now, const char *why) {
    enterResult(now, RES_NO_WINNER);
    lcdUiShow("NO WINNER", why);
    printf("Round %lu: NO WINNER (%s)\n", (unsigned long)round_no, why);
}

static void noLink(void) {
    printf("Round %lu: no answer from player %d - no link\n",
           (unsigned long)round_no, otherPlayer());
    fpgaSetArmed(0);
    audioTestTone(150);                 // short beep; also stops the intro
    result = RES_NO_LINK;
    leader = 0;
    char l1[LCD_UI_LINE];
    snprintf(l1, sizeof l1, "No link to P%d", otherPlayer());
    lcdUiShow(l1, "Check Wi-Fi");
    state = ST_IDLE;
}

// START from the other board: answer ACK and start the same round.
static void onStart(uint32_t wait, uint32_t now) {
    if (wait < DUEL_WAIT_MIN_MS || wait > DUEL_WAIT_MAX_MS) return;
    // Both boards pressed Start at the same moment: player 1 leads.
    if (leader && !acked && player == 1 && (state == ST_INTRO || state == ST_WAIT)) return;

    leader = 0;
    acked  = 1;
    sendMsg("ACK", wait);
    beginRound(now, wait);
}

// ACK from the other board: it started rtt/2 after us, so DRAW moves later
// by that much and both DRAWs line up.
static void onAck(uint32_t wait, uint32_t now) {
    if (!leader || acked || wait != start_wait) return;
    if (state != ST_INTRO && state != ST_WAIT) return;

    uint32_t rtt = now - t_start_sent;
    acked    = 1;
    wait_ms += rtt / 2;
    printf("  player %d answered: round trip %lu ms, DRAW moved %lu ms later\n",
           otherPlayer(), (unsigned long)rtt, (unsigned long)(rtt / 2));
}

static void onLost(int why, uint32_t now) {
    switch (state) {
    case ST_INTRO:
    case ST_WAIT:
    case ST_DRAWN:
    case ST_SHOT:
        other_why = why;
        win(now);
        break;

    case ST_RESULT:
        // We had already lost too (e.g. both misfired, or both got hit).
        // Repeats of a LOST we already counted are ignored.
        if (result == RES_LOSE && other_why == WHY_NONE) {
            other_why = why;
            noWinner(now, (my_why == WHY_HIT && why == WHY_HIT) ? "Both got hit"
                                                                : "Both lost");
        }
        break;

    default:
        break;                          // a late repeat after the round
    }
}

///////////////////////////////////////////////////////////////////////////////
// Public functions (two-board version)
///////////////////////////////////////////////////////////////////////////////

void duelInit(int imu_ok) {
    pinMode(DUEL_START_BTN, GPIO_INPUT);
    pinResistor(DUEL_START_BTN, GPIO_PULL_UP);

    player = PLAYER;                    // config.h: set per board

    // Sanity check only (never blocks): if the FPGA answers and says it is
    // the other player, its MY_ID and config.h's PLAYER don't match.
    // Bits 7-6 of a real status byte are always 0.
    uint8_t status = fpgaReadStatus();
    int fpga_player = (status & FPGA_STATUS_ME_P2) ? 2 : 1;
    printf("FPGA status byte: %u (0x20/32 or 0x30/48 right after an FPGA reset; "
           "0 or 255 = FPGA not answering on SPI). CS on %s.\n", (unsigned)status,
           FPGA_CS_ON_PA11 ? "PA11 (SW7 switch 5 ON)" : "PB1 (D6 jumper to P20, SW7 switch 5 OFF)");
    if (status == 0x00 || status == 0xFF) {
#if FPGA_CS_ON_PA11
        printf("WARNING: no answer from the FPGA over SPI. Check SW7 switches 5-8 ON "
               "and that the FPGA is programmed and running.\n");
#else
        printf("WARNING: no answer from the FPGA over SPI. Check the PB1 (D6) -> P20 "
               "jumper, SW7 switch 5 OFF, switches 6-8 ON, and that the FPGA is programmed.\n");
#endif
    } else if ((status & 0xC0) == 0 && fpga_player != player) {
        printf("WARNING: config.h says player %d but the FPGA says player %d. "
               "Check MY_ID in FPGA2/ir_test_top.sv and PLAYER in config.h.\n",
               player, fpga_player);
    }

    fpgaSetMotionLock(0);               // the duel does its own motion checks
    fpgaSetArmed(0);                    // armed only during a round

    printf("\nCowboy duel, two boards over Wi-Fi. This board is player %d.\n", player);
    printf("SW6 test mode must be OFF on both boards.\n");
    printf("Clock: %s\n", clockLockedToCrystal()
                          ? "locked to the 32.768 kHz crystal"
                          : "crystal did NOT start (wait timing may differ by ~1%)");
    printf("IMU: %s\n", imu_ok ? "found"
                               : "NOT found (no swing or aim misfires, no angles)");
    printf("Start a round from the phone (LaserTagDuel Wi-Fi, "
           "http://192.168.4.1) or with SW3.\n\n");

    showIdle();
}

void duelWebStart(uint32_t now) {
    if (state == ST_IDLE) leaderStart(now);
}

void duelLinkLine(const char *msg, uint32_t now) {
    const char *comma = strchr(msg, ',');
    if (!comma) return;
    uint32_t value = (uint32_t)strtoul(comma + 1, NULL, 10);
    int      n     = (int)(comma - msg);

    if (n == 5 && strncmp(msg, "START", 5) == 0) {
        onStart(value, now);
    } else if (n == 3 && strncmp(msg, "ACK", 3) == 0) {
        onAck(value, now);
    } else if (n == 4 && strncmp(msg, "LOST", 4) == 0) {
        onLost((int)value, now);
    } else if (n == 4 && strncmp(msg, "LINK", 4) == 0) {
        int up = value ? 1 : 0;
        if (up != link_up) {
            link_up = up;
            printf("Wi-Fi link to player %d %s\n", otherPlayer(), up ? "up" : "DOWN");
            if (state == ST_IDLE && result == RES_NONE) showIdle();
        }
    }
}

void duelStatusLine(char *buf, int size, uint32_t now) {
    (void)now;
    int phase;
    switch (state) {
    case ST_INTRO:
    case ST_WAIT:   phase = 1; break;
    case ST_DRAWN:
    case ST_SHOT:   phase = 2; break;
    case ST_RESULT: phase = 3; break;
    default:        phase = (result != RES_NONE) ? 3 : 0; break;
    }
    int why = (result == RES_WIN)  ? other_why
            : (result == RES_LOSE) ? my_why : WHY_NONE;
    unsigned long shot = shot_fired ? (unsigned long)(t_fire - t_draw) : 0ul;

    snprintf(buf, size, "DL,%d,%d,%d,%lu,%d,%d,%lu", phase, (int)result, why,
             shot, player, link_up, (unsigned long)round_no);
}

void duelService(uint32_t now) {
    int fired = fpgaFirePending();      // reading clears them; events that
    int hit   = fpgaHitPending();       // don't matter in a state are dropped

    if (hit_sound_pending && !audioBusy()) {
        hit_sound_pending = 0;
        audioPlay(hit_sound, HIT_SOUND_LENGTH);
    }

    // Repeat LOST a few times, in case one Wi-Fi message is dropped
    if (lost_left > 0 && (now - t_lost_sent) >= LOST_SEND_GAP_MS) {
        sendMsg("LOST", (uint32_t)my_why);
        lost_left--;
        t_lost_sent = now;
    }

    // Leader: no ACK yet. Send START again (same round, new wait), or give up.
    if (leader && !acked && (state == ST_INTRO || state == ST_WAIT) &&
        (now - t_start_sent) >= DUEL_ACK_TIMEOUT_MS) {
        if (start_tries < DUEL_START_TRIES) {
            start_tries++;
            printf("  no answer, sending START again (try %d of %d)\n",
                   start_tries, DUEL_START_TRIES);
            sendStart(now);
            round_no--;                 // the same round, restarted
            beginRound(now, start_wait);
        } else {
            noLink();
        }
        return;
    }

    switch (state) {
    case ST_IDLE:
        if (startPressed(now)) leaderStart(now);
        break;

    case ST_INTRO:
    case ST_WAIT:
        // Hits now are the other player misfiring: their LOST will follow.
        if (fired) { lose(now, WHY_EARLY); break; }

        if (imuPresent()) {
            int32_t swing = imuSwingTenths();
            if (swing > max_swing) max_swing = swing;
            if (swing > DUEL_SWING_DEG * 10) { lose(now, WHY_SWING); break; }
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
        if (hit) { lose(now, WHY_HIT); break; }
        if (fired) {
            t_fire     = now;
            shot_fired = 1;
            fpgaSetArmed(0);            // one shot per round
            shot_elev  = imuElevationTenths();
            shot_yaw   = imuYawTenths();
            if (imuPresent() && (shot_elev < DUEL_AIM_MIN_DEG * 10 ||
                                 shot_elev > DUEL_AIM_MAX_DEG * 10)) {
                lose(now, WHY_AIM);
                break;
            }
            audioPlay(shot_sound, SHOT_SOUND_LENGTH);
            state = ST_SHOT;
        } else if ((now - t_draw) >= DUEL_SHOT_TIMEOUT_MS) {
            lose(now, WHY_SLOW);
        }
        break;

    case ST_SHOT:
        // Waiting for the other board's LOST (our shot hit, or they were too
        // slow) or for their shot to hit us.
        if (hit) { lose(now, WHY_HIT); break; }
        if ((now - t_draw) >= DUEL_SHOT_TIMEOUT_MS + 1000) noWinner(now, "Both missed");
        break;

    case ST_RESULT:
        if ((now - t_result) >= DUEL_RESULT_WINDOW_MS && lost_left == 0) {
            state  = ST_IDLE;
            leader = 0;
            printf("Start the next round from the phone or with SW3.\n\n");
        }
        break;
    }
}
#endif
