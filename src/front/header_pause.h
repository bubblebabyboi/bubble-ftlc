// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// Stop a compile after the main file's #includes, and go on later with any text for the rest of the file:
// src/driver/keep_headers.cpp.
//
// The paused compile reads the main file with its rest skipped:
//
//     #include "big.h"
//     #if 1-1
//     __ftl_rest_begin
//     (the rest of the file as it was)
//     __ftl_rest_pad
//     ""                     many times: room for the lines and strings of another rest
//     __ftl_rest_end
//     #endif
//
// So whatever the compiler decides from the words of the whole file, it decides as for the whole file. The #if is one
// that only the preprocessor works out: before that, the files that the rest includes are found and read like all others,
// and another rest has to include the same ones. The rest given
// later takes the line numbers, the strings and the places in the token stream that it has in a compile without a pause.
// Whatever could make a difference ends in give_up(): the caller then compiles in the ordinary way.
//
// Before it waits, the compiler reads the bodies of the functions that the headers use, which it otherwise does at the
// end of the file, and of those that the main file uses as it is now. So the functions and the data of the program can
// come in another order than in an ordinary compile.
//
// At the end of the file such a body could have found more: another overload, a specialization, the destructor of a class
// that the headers only declare. The parser notes what it looks up while it reads ahead, and gives up when the rest
// declares any of that. The caller can then pause after the headers without reading anything ahead: that takes longer, and
// needs none of these rules.

#pragma once

#include "front/lexer.h"

namespace Ftl {

struct HeaderPause {
    // Waits until there is a rest to compile. It returns in a new process, once for each rest.
    void (*wait)(HeaderPause&) = nullptr;
    // Starts a copy of the process that compiles the rest the file has now, and returns what it reports. In the copy,
    // it returns with `report_to` set. Without this function nothing is read ahead.
    Vec<u64> (*rehearse)(HeaderPause&) = nullptr;
    // Whether bodies are read ahead at the moment, and whether the rest of the file seems to have `using namespace std`:
    // that counts for them too.
    bool reading = false, rest_uses_std = false;
    int report_to = -1;
    void (*report)(HeaderPause&, const Vec<u64>&) = nullptr;
    // Whether the library parts chosen from the words of the whole file are the same with this rest. This takes a while:
    // the process that waits finds out while the new one compiles.
    bool (*same_choice)(void* arg, StringView rest) = nullptr;
    // Messages quote this rest from now on.
    void (*show)(void* arg, StringView rest) = nullptr;
    void *choice_arg = nullptr, *show_arg = nullptr;
    void* library = nullptr;
    StringView rest;
    // Room for the tokens of a rest.
    usize token_room = 0;

    // What lex() leaves.
    u32 line = 0, last_line = 0;
    usize tokens_before = 0, tokens_after = 0;
    struct Slots {
        usize at = 0, n = 0;
    } raw_strings, macro_strings, final_strings;
    bool rest_throws = false;
    bool usable = false;
    // The files that the #includes of the main file name, and whether lex_rest() is at work, which looks them up here.
    Vec<Pair<String, i32>> files;
    bool in_rest = false;
    static String name_of_file(StringView name, bool angle, bool next) {
        return String(next ? "+" : "") + (angle ? '<' : '"') + String(name);
    }
    // The compile writes an object, which lists what the file uses: nothing in it may come from an older version.
    bool exact_uses = false;
    // A program of several files, and which of them is paused. In C++ that is the place of the file: those after it are
    // read again each time. In C the file is moved to the end, and `place` is where it stood. Whatever goes by the order of
    // the files gives up then.
    usize units = 0, unit = 0, place = 0;
    bool moved = false;
    // The pause is at the end of a large C file. `functions` are those whose bodies may change, by the lines that they have in
    // the compile, and `edits` the ones that have, with the place of the new text in `rest`: src/front/edited_functions.cpp.
    bool at_end = false;
    struct Function {
        u32 line;
        SrcLoc open, close;               // its { and }
        usize from = 0, body = 0, to = 0;  // in the text
        bool has_line = false;             // such as an assert()
    };
    struct Edit {
        usize from, to;
        u32 line, function;
    };
    Vec<Function> functions;
    Vec<Edit> edits;
    Vec<u32> line_uses;  // the lines whose number the program contains
    // Strings in the files after the paused one.
    usize later_strings = 0;
    Shared<void> state;
};
inline HeaderPause* header_pause = nullptr;
inline bool pauses_at_end() { return header_pause && header_pause->at_end; }
inline void uses_line(u32 line) {
    if (pauses_at_end()) [[unlikely]] header_pause->line_uses.push_back(line);
}
inline constexpr usize header_pause_strings = usize{1} << 14;

[[noreturn]] void give_up();

void lex_rest(HeaderPause& hp, LexResult& lx, Vec<Token>& out);
bool library_covers(void* load, const Token* t, usize n, usize strings_from, LexResult& lx);

}
