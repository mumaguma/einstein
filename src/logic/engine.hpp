// SPDX-License-Identifier: GPL-2.0-or-later
// Puzzle rules and generator derived from Einstein Puzzle 2.0.
// Copyright (C) 2003-2005 Alexander Babichev, Flowix
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#pragma once

#include "rng.hpp"

#include <memory>
#include <ostream>
#include <string>
#include <vector>

constexpr int PUZZLE_SIZE = 6;

struct SolvedPuzzle {
    int cell[PUZZLE_SIZE][PUZZLE_SIZE]{}; // [row][col], values 1..6
};

class Possibilities {
public:
    Possibilities();

    void exclude(int col, int row, int element);
    void set(int col, int row, int element);
    bool isPossible(int col, int row, int element) const;
    bool isDefined(int col, int row) const;
    int getDefined(int col, int row) const;
    int getPosition(int row, int element) const;
    bool isSolved() const;
    bool isValid(const SolvedPuzzle& puzzle) const;
    void reset();
    void checkSingles(int row);

    short at(int col, int row, int elementIndex) const { return pos_[col][row][elementIndex]; }
    void setRaw(int col, int row, int elementIndex, short value) { pos_[col][row][elementIndex] = value; }

private:
    short pos_[PUZZLE_SIZE][PUZZLE_SIZE][PUZZLE_SIZE]{};
};

enum class ShowOpt { Vert, Horiz, Nothing };

enum class HintKind { Near, LeftOf, Between, Under, Open };

struct HintVisual {
    HintKind kind = HintKind::Open;
    ShowOpt show = ShowOpt::Nothing;
    int row1 = 0;
    int thing1 = 1;
    int row2 = 0;
    int thing2 = 1;
    int row3 = 0;
    int thing3 = 1;
    int openCol = 0;
};

class Rule {
public:
    virtual ~Rule() = default;
    virtual std::string text() const = 0;
    virtual bool apply(Possibilities& pos) = 0;
    virtual bool applyOnStart() const { return false; }
    virtual ShowOpt show() const { return ShowOpt::Nothing; }
    virtual HintVisual visual() const = 0;
    virtual std::unique_ptr<Rule> clone() const = 0;
    virtual std::string typeName() const = 0;
    virtual void writeBody(std::ostream& out) const = 0;
};

using RuleList = std::vector<std::unique_ptr<Rule>>;

std::unique_ptr<Rule> makeRule(const std::string& typeName, const int* body, int count);

void genPuzzle(SolvedPuzzle& puzzle, RuleList& rules, Random& rng);
bool canSolve(const SolvedPuzzle& puzzle, const RuleList& rules);
void openInitial(Possibilities& possib, const RuleList& rules);
void countHints(const RuleList& rules, int& vert, int& horiz);

struct HintSlot {
    int ruleIndex = -1;
    bool hidden = false;
};

struct LogicSnapshot {
    Possibilities possibilities;
    std::vector<HintSlot> horizontal;
    std::vector<HintSlot> vertical;
    bool showHidden = false;
};

class PuzzleLogic {
public:
    PuzzleLogic();

    void newGame(Random& rng);
    void restart();

    const SolvedPuzzle& solved() const { return solved_; }
    Possibilities& possibilities() { return possibilities_; }
    const Possibilities& possibilities() const { return possibilities_; }
    const RuleList& rules() const { return rules_; }
    const std::vector<HintSlot>& horizontal() const { return horizontal_; }
    const std::vector<HintSlot>& vertical() const { return vertical_; }
    bool showHidden() const { return showHidden_; }
    bool scoreEligible() const { return scoreEligible_; }
    void markIneligible() { scoreEligible_ = false; }
    int elapsedMs() const { return elapsedMs_; }
    void setElapsedMs(int ms) { elapsedMs_ = ms; }
    void addElapsedMs(int ms) { elapsedMs_ += ms; }

    bool place(int col, int row, int element);
    bool excludeMark(int col, int row, int element);
    bool toggleHint(bool horizontal, int slot);
    void toggleShowHidden();

    LogicSnapshot capture() const;
    void restore(const LogicSnapshot& snap);

    std::string serialize(const std::string rowSets[PUZZLE_SIZE]) const;
    bool deserialize(const std::string& data, std::string rowSets[PUZZLE_SIZE], std::string& error);

private:
    void adopt(SolvedPuzzle solved, RuleList rules);
    void resetBoard();

    SolvedPuzzle solved_{};
    SolvedPuzzle savedSolved_{};
    RuleList rules_;
    RuleList savedRules_;
    Possibilities possibilities_;
    std::vector<HintSlot> horizontal_;
    std::vector<HintSlot> vertical_;
    bool showHidden_ = false;
    bool scoreEligible_ = true;
    int elapsedMs_ = 0;
};
