/* Text on the 800x600 screen, 66 x 37 characters, drawn by the CPU. Only what has changed is drawn. CC0. */
#pragma once
#include "hw.h"
#define COLS 66
#define ROWS 37
void textClear(u screen); void textAt(u row, u col, u colour, const char *s); void textLine(u row, u colour, const char *s); /* the rest of the line is emptied */
void box(int x, int y, int w, int h, u colour); void pointer(int x, int y); /* pointer: takes the old one away first; -1 = none */
char *say(char *to, const char *form, ...);       /* %u %d %x %s %c with a width ("%5u", "%08x"), %f: thousandths with 2 digits ("12.34" from 12345); %% is a percent sign; returns the end */
