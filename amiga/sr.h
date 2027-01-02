#ifndef SR_H
#define SR_H

#define SR_PATH 255
#define SR_TEXT 127
#if !defined(SR_WARPOS) && !defined(__amigaos4__)
#define SR_CLASSIC
#endif

int sr_command(const char *command, char *reply, int capacity);
int sr_window_command(const char *command, char *reply, int capacity);
#ifdef SR_WARPOS
unsigned long sr_poll(unsigned long mask);
#else
void sr_step(void);
#endif
void sr_release(void);
int sr_busy(void);
int sr_paused(void);
int sr_scope(void);
int sr_order(void);
int sr_unique(void);
int sr_copies(int index);
const char *sr_origin(int index);
unsigned long sr_position(void);
unsigned long sr_file_size(void);
int sr_code(void);
int sr_count(void);
int sr_total(void);
int sr_length(int index);
int sr_mark(int index);
const char *sr_answer(const char *fallback);
void sr_replied(void);
unsigned long sr_budget(void);
unsigned long sr_used(void);
const char *sr_member(int index);
int sr_number(int index);
const char *sr_row(int index);
unsigned long sr_offset(int index);
const char *sr_status(void);
const char *sr_find(void);
const char *sr_filter(void);
const char *sr_mode(void);
int sr_case(void);
int sr_regex(void);
const char *sr_format(void);
int sr_packed(void);
unsigned long sr_progress(void);
const char *sr_current(void);
const char *sr_path(void);

#endif
