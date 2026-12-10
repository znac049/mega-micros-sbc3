/*
MIT License

Copyright (c) 2026 Bob Green

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

// man: what its parts share

#ifndef _MAN_H_
#define _MAN_H_

#include <curses.h>

// A line of the formatted page: characters, with their attributes
typedef struct line {
    chtype *cells;
    int len;
} line_t;

typedef struct page {
    line_t *lines;
    int count;
    int room;
} page_t;

// Markdown to lines, width columns wide (render.c)
void render_markdown(const char *text, int width, page_t *page);
void free_page(page_t *page);

// Showing a page, a screen at a time (pager.c)
void page_through(page_t *page, const char *title);

// The help in the pager (man.c)
extern const char *pager_help;

#endif
