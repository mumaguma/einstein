// SPDX-License-Identifier: GPL-2.0-or-later
// Derived from Einstein Puzzle 2.0 by Flowix.
// Copyright (C) 2003-2005 Alexander Babichev, Flowix
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#include "engine.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace {

std::string thingName(int row, int thing) {
    std::string s;
    s.push_back(static_cast<char>('A' + row));
    s += std::to_string(thing);
    return s;
}

void shuffleRow(int (&row)[PUZZLE_SIZE]) {
    for (int i = 0; i < PUZZLE_SIZE; ++i)
        row[i] = i + 1;
    for (int n = 0; n < 30; ++n) {
        int a = static_cast<int>((static_cast<double>(PUZZLE_SIZE) * std::rand()) / (RAND_MAX + 1.0));
        int b = static_cast<int>((static_cast<double>(PUZZLE_SIZE) * std::rand()) / (RAND_MAX + 1.0));
        if (a < 0 || a >= PUZZLE_SIZE || b < 0 || b >= PUZZLE_SIZE)
            throw std::runtime_error("shuffle index");
        std::swap(row[a], row[b]);
    }
}

class NearRule final : public Rule {
public:
    NearRule(const SolvedPuzzle& puzzle, Random& rng) {
        const int col1 = rng.genInt(PUZZLE_SIZE);
        row1_ = rng.genInt(PUZZLE_SIZE);
        thing1_ = puzzle.cell[row1_][col1];
        int col2;
        if (col1 == 0)
            col2 = 1;
        else if (col1 == PUZZLE_SIZE - 1)
            col2 = PUZZLE_SIZE - 2;
        else if (rng.genInt(2))
            col2 = col1 + 1;
        else
            col2 = col1 - 1;
        row2_ = rng.genInt(PUZZLE_SIZE);
        thing2_ = puzzle.cell[row2_][col2];
    }

    NearRule(int r1, int t1, int r2, int t2) : row1_(r1), thing1_(t1), row2_(r2), thing2_(t2) {}

    std::string text() const override {
        return thingName(row1_, thing1_) + " is near to " + thingName(row2_, thing2_);
    }
    ShowOpt show() const override { return ShowOpt::Horiz; }
    std::string typeName() const override { return "near"; }
    std::unique_ptr<Rule> clone() const override {
        return std::make_unique<NearRule>(row1_, thing1_, row2_, thing2_);
    }
    HintVisual visual() const override {
        HintVisual v;
        v.kind = HintKind::Near;
        v.show = ShowOpt::Horiz;
        v.row1 = row1_;
        v.thing1 = thing1_;
        v.row2 = row2_;
        v.thing2 = thing2_;
        return v;
    }
    void writeBody(std::ostream& out) const override {
        out << row1_ << ' ' << thing1_ << ' ' << row2_ << ' ' << thing2_;
    }

    bool apply(Possibilities& pos) override {
        bool changed = false;
        for (int i = 0; i < PUZZLE_SIZE; ++i) {
            if (applyToCol(pos, i, row1_, thing1_, row2_, thing2_))
                changed = true;
            if (applyToCol(pos, i, row2_, thing2_, row1_, thing1_))
                changed = true;
        }
        if (changed)
            apply(pos);
        return changed;
    }

private:
    static bool applyToCol(Possibilities& pos, int col, int nearRow, int nearNum, int thisRow, int thisNum) {
        const bool hasLeft = col != 0 && pos.isPossible(col - 1, nearRow, nearNum);
        const bool hasRight = col != PUZZLE_SIZE - 1 && pos.isPossible(col + 1, nearRow, nearNum);
        if (!hasRight && !hasLeft && pos.isPossible(col, thisRow, thisNum)) {
            pos.exclude(col, thisRow, thisNum);
            return true;
        }
        return false;
    }

    int row1_ = 0;
    int thing1_ = 1;
    int row2_ = 0;
    int thing2_ = 1;
};

class DirectionRule final : public Rule {
public:
    DirectionRule(const SolvedPuzzle& puzzle, Random& rng) {
        row1_ = rng.genInt(PUZZLE_SIZE);
        row2_ = rng.genInt(PUZZLE_SIZE);
        const int col1 = rng.genInt(PUZZLE_SIZE - 1);
        const int col2 = rng.genInt(PUZZLE_SIZE - col1 - 1) + col1 + 1;
        thing1_ = puzzle.cell[row1_][col1];
        thing2_ = puzzle.cell[row2_][col2];
    }
    DirectionRule(int r1, int t1, int r2, int t2) : row1_(r1), thing1_(t1), row2_(r2), thing2_(t2) {}

    std::string text() const override {
        return thingName(row1_, thing1_) + " is from the left of " + thingName(row2_, thing2_);
    }
    ShowOpt show() const override { return ShowOpt::Horiz; }
    std::string typeName() const override { return "direction"; }
    std::unique_ptr<Rule> clone() const override {
        return std::make_unique<DirectionRule>(row1_, thing1_, row2_, thing2_);
    }
    HintVisual visual() const override {
        HintVisual v;
        v.kind = HintKind::LeftOf;
        v.show = ShowOpt::Horiz;
        v.row1 = row1_;
        v.thing1 = thing1_;
        v.row2 = row2_;
        v.thing2 = thing2_;
        return v;
    }
    void writeBody(std::ostream& out) const override {
        out << row1_ << ' ' << thing1_ << ' ' << row2_ << ' ' << thing2_;
    }

    bool apply(Possibilities& pos) override {
        bool changed = false;
        for (int i = 0; i < PUZZLE_SIZE; ++i) {
            if (pos.isPossible(i, row2_, thing2_)) {
                pos.exclude(i, row2_, thing2_);
                changed = true;
            }
            if (pos.isPossible(i, row1_, thing1_))
                break;
        }
        for (int i = PUZZLE_SIZE - 1; i >= 0; --i) {
            if (pos.isPossible(i, row1_, thing1_)) {
                pos.exclude(i, row1_, thing1_);
                changed = true;
            }
            if (pos.isPossible(i, row2_, thing2_))
                break;
        }
        return changed;
    }

private:
    int row1_ = 0;
    int thing1_ = 1;
    int row2_ = 0;
    int thing2_ = 1;
};

class OpenRule final : public Rule {
public:
    OpenRule(const SolvedPuzzle& puzzle, Random& rng) {
        col_ = rng.genInt(PUZZLE_SIZE);
        row_ = rng.genInt(PUZZLE_SIZE);
        thing_ = puzzle.cell[row_][col_];
    }
    OpenRule(int col, int row, int thing) : col_(col), row_(row), thing_(thing) {}

    std::string text() const override {
        return thingName(row_, thing_) + " is at column " + std::to_string(col_ + 1);
    }
    bool applyOnStart() const override { return true; }
    ShowOpt show() const override { return ShowOpt::Nothing; }
    std::string typeName() const override { return "open"; }
    std::unique_ptr<Rule> clone() const override { return std::make_unique<OpenRule>(col_, row_, thing_); }
    HintVisual visual() const override {
        HintVisual v;
        v.kind = HintKind::Open;
        v.show = ShowOpt::Nothing;
        v.row1 = row_;
        v.thing1 = thing_;
        v.openCol = col_;
        return v;
    }
    void writeBody(std::ostream& out) const override {
        out << col_ << ' ' << row_ << ' ' << thing_;
    }
    bool apply(Possibilities& pos) override {
        if (!pos.isDefined(col_, row_)) {
            pos.set(col_, row_, thing_);
            return true;
        }
        return false;
    }

private:
    int col_ = 0;
    int row_ = 0;
    int thing_ = 1;
};

class UnderRule final : public Rule {
public:
    UnderRule(const SolvedPuzzle& puzzle, Random& rng) {
        const int col = rng.genInt(PUZZLE_SIZE);
        row1_ = rng.genInt(PUZZLE_SIZE);
        thing1_ = puzzle.cell[row1_][col];
        do {
            row2_ = rng.genInt(PUZZLE_SIZE);
        } while (row2_ == row1_);
        thing2_ = puzzle.cell[row2_][col];
    }
    UnderRule(int r1, int t1, int r2, int t2) : row1_(r1), thing1_(t1), row2_(r2), thing2_(t2) {}

    std::string text() const override {
        return thingName(row1_, thing1_) + " is the same column as " + thingName(row2_, thing2_);
    }
    ShowOpt show() const override { return ShowOpt::Vert; }
    std::string typeName() const override { return "under"; }
    std::unique_ptr<Rule> clone() const override {
        return std::make_unique<UnderRule>(row1_, thing1_, row2_, thing2_);
    }
    HintVisual visual() const override {
        HintVisual v;
        v.kind = HintKind::Under;
        v.show = ShowOpt::Vert;
        v.row1 = row1_;
        v.thing1 = thing1_;
        v.row2 = row2_;
        v.thing2 = thing2_;
        return v;
    }
    void writeBody(std::ostream& out) const override {
        out << row1_ << ' ' << thing1_ << ' ' << row2_ << ' ' << thing2_;
    }
    bool apply(Possibilities& pos) override {
        bool changed = false;
        for (int i = 0; i < PUZZLE_SIZE; ++i) {
            if (!pos.isPossible(i, row1_, thing1_) && pos.isPossible(i, row2_, thing2_)) {
                pos.exclude(i, row2_, thing2_);
                changed = true;
            }
            if (!pos.isPossible(i, row2_, thing2_) && pos.isPossible(i, row1_, thing1_)) {
                pos.exclude(i, row1_, thing1_);
                changed = true;
            }
        }
        return changed;
    }

private:
    int row1_ = 0;
    int thing1_ = 1;
    int row2_ = 0;
    int thing2_ = 1;
};

class BetweenRule final : public Rule {
public:
    BetweenRule(const SolvedPuzzle& puzzle, Random& rng) {
        centerRow_ = rng.genInt(PUZZLE_SIZE);
        row1_ = rng.genInt(PUZZLE_SIZE);
        row2_ = rng.genInt(PUZZLE_SIZE);
        const int centerCol = rng.genInt(PUZZLE_SIZE - 2) + 1;
        centerThing_ = puzzle.cell[centerRow_][centerCol];
        if (rng.genInt(2)) {
            thing1_ = puzzle.cell[row1_][centerCol - 1];
            thing2_ = puzzle.cell[row2_][centerCol + 1];
        } else {
            thing1_ = puzzle.cell[row1_][centerCol + 1];
            thing2_ = puzzle.cell[row2_][centerCol - 1];
        }
    }
    BetweenRule(int r1, int t1, int r2, int t2, int cr, int ct)
        : row1_(r1), thing1_(t1), row2_(r2), thing2_(t2), centerRow_(cr), centerThing_(ct) {}

    std::string text() const override {
        return thingName(centerRow_, centerThing_) + " is between " + thingName(row1_, thing1_) +
               " and " + thingName(row2_, thing2_);
    }
    ShowOpt show() const override { return ShowOpt::Horiz; }
    std::string typeName() const override { return "between"; }
    std::unique_ptr<Rule> clone() const override {
        return std::make_unique<BetweenRule>(row1_, thing1_, row2_, thing2_, centerRow_, centerThing_);
    }
    HintVisual visual() const override {
        HintVisual v;
        v.kind = HintKind::Between;
        v.show = ShowOpt::Horiz;
        v.row1 = row1_;
        v.thing1 = thing1_;
        v.row2 = row2_;
        v.thing2 = thing2_;
        v.row3 = centerRow_;
        v.thing3 = centerThing_;
        return v;
    }
    void writeBody(std::ostream& out) const override {
        out << row1_ << ' ' << thing1_ << ' ' << row2_ << ' ' << thing2_ << ' ' << centerRow_ << ' '
            << centerThing_;
    }

    bool apply(Possibilities& pos) override {
        bool changed = false;
        if (pos.isPossible(0, centerRow_, centerThing_)) {
            changed = true;
            pos.exclude(0, centerRow_, centerThing_);
        }
        if (pos.isPossible(PUZZLE_SIZE - 1, centerRow_, centerThing_)) {
            changed = true;
            pos.exclude(PUZZLE_SIZE - 1, centerRow_, centerThing_);
        }

        bool goodLoop;
        do {
            goodLoop = false;
            for (int i = 1; i < PUZZLE_SIZE - 1; ++i) {
                if (pos.isPossible(i, centerRow_, centerThing_)) {
                    const bool pair =
                        (pos.isPossible(i - 1, row1_, thing1_) && pos.isPossible(i + 1, row2_, thing2_)) ||
                        (pos.isPossible(i - 1, row2_, thing2_) && pos.isPossible(i + 1, row1_, thing1_));
                    if (!pair) {
                        pos.exclude(i, centerRow_, centerThing_);
                        goodLoop = true;
                    }
                }
            }
            for (int i = 0; i < PUZZLE_SIZE; ++i) {
                if (pos.isPossible(i, row2_, thing2_)) {
                    const bool left = i >= 2 && pos.isPossible(i - 1, centerRow_, centerThing_) &&
                                      pos.isPossible(i - 2, row1_, thing1_);
                    const bool right = i < PUZZLE_SIZE - 2 && pos.isPossible(i + 1, centerRow_, centerThing_) &&
                                       pos.isPossible(i + 2, row1_, thing1_);
                    if (!left && !right) {
                        pos.exclude(i, row2_, thing2_);
                        goodLoop = true;
                    }
                }
                if (pos.isPossible(i, row1_, thing1_)) {
                    const bool left = i >= 2 && pos.isPossible(i - 1, centerRow_, centerThing_) &&
                                      pos.isPossible(i - 2, row2_, thing2_);
                    const bool right = i < PUZZLE_SIZE - 2 && pos.isPossible(i + 1, centerRow_, centerThing_) &&
                                       pos.isPossible(i + 2, row2_, thing2_);
                    if (!left && !right) {
                        pos.exclude(i, row1_, thing1_);
                        goodLoop = true;
                    }
                }
            }
            if (goodLoop)
                changed = true;
        } while (goodLoop);
        return changed;
    }

private:
    int row1_ = 0;
    int thing1_ = 1;
    int row2_ = 0;
    int thing2_ = 1;
    int centerRow_ = 0;
    int centerThing_ = 1;
};

std::unique_ptr<Rule> genOne(const SolvedPuzzle& puzzle, Random& rng) {
    switch (rng.genInt(14)) {
    case 0:
    case 1:
    case 2:
    case 3:
        return std::make_unique<NearRule>(puzzle, rng);
    case 4:
        return std::make_unique<OpenRule>(puzzle, rng);
    case 5:
    case 6:
        return std::make_unique<UnderRule>(puzzle, rng);
    case 7:
    case 8:
    case 9:
    case 10:
        return std::make_unique<DirectionRule>(puzzle, rng);
    case 11:
    case 12:
    case 13:
        return std::make_unique<BetweenRule>(puzzle, rng);
    default:
        return genOne(puzzle, rng);
    }
}

RuleList cloneRules(const RuleList& rules) {
    RuleList out;
    out.reserve(rules.size());
    for (const auto& rule : rules)
        out.push_back(rule->clone());
    return out;
}

void genRules(const SolvedPuzzle& puzzle, RuleList& rules, Random& rng) {
    bool done = false;
    do {
        auto rule = genOne(puzzle, rng);
        if (!rule)
            continue;
        const std::string label = rule->text();
        bool duplicate = false;
        for (const auto& existing : rules) {
            if (existing->text() == label) {
                duplicate = true;
                break;
            }
        }
        if (duplicate)
            continue;
        rules.push_back(std::move(rule));
        done = canSolve(puzzle, rules);
    } while (!done);
}

void removeRules(const SolvedPuzzle& puzzle, RuleList& rules) {
    bool possible;
    do {
        possible = false;
        for (size_t i = 0; i < rules.size(); ++i) {
            RuleList without;
            without.reserve(rules.size() - 1);
            for (size_t j = 0; j < rules.size(); ++j) {
                if (j != i)
                    without.push_back(std::move(rules[j]));
            }
            if (canSolve(puzzle, without)) {
                rules = std::move(without);
                possible = true;
                break;
            }
            size_t k = 0;
            RuleList restored;
            restored.reserve(without.size() + 1);
            for (size_t j = 0; j < rules.size(); ++j) {
                if (j == i)
                    restored.push_back(std::move(rules[j]));
                else
                    restored.push_back(std::move(without[k++]));
            }
            rules = std::move(restored);
        }
    } while (possible);
}

} // namespace

Possibilities::Possibilities() { reset(); }

void Possibilities::reset() {
    for (int col = 0; col < PUZZLE_SIZE; ++col)
        for (int row = 0; row < PUZZLE_SIZE; ++row)
            for (int k = 0; k < PUZZLE_SIZE; ++k)
                pos_[col][row][k] = static_cast<short>(k + 1);
}

void Possibilities::checkSingles(int row) {
    int cellsCnt[PUZZLE_SIZE];
    int elsCnt[PUZZLE_SIZE];
    int elements[PUZZLE_SIZE];
    int elCells[PUZZLE_SIZE];
    std::memset(cellsCnt, 0, sizeof(cellsCnt));
    std::memset(elsCnt, 0, sizeof(elsCnt));
    std::memset(elements, 0, sizeof(elements));
    std::memset(elCells, 0, sizeof(elCells));

    for (int col = 0; col < PUZZLE_SIZE; ++col) {
        for (int i = 0; i < PUZZLE_SIZE; ++i) {
            if (pos_[col][row][i]) {
                elsCnt[i]++;
                elCells[i] = col;
                cellsCnt[col]++;
                elements[col] = i + 1;
            }
        }
    }

    bool changed = false;
    for (int col = 0; col < PUZZLE_SIZE; ++col) {
        if (cellsCnt[col] == 1 && elsCnt[elements[col] - 1] != 1) {
            const int e = elements[col] - 1;
            for (int i = 0; i < PUZZLE_SIZE; ++i)
                if (i != col)
                    pos_[i][row][e] = 0;
            changed = true;
        }
    }
    for (int el = 0; el < PUZZLE_SIZE; ++el) {
        if (elsCnt[el] == 1 && cellsCnt[elCells[el]] != 1) {
            const int col = elCells[el];
            for (int i = 0; i < PUZZLE_SIZE; ++i)
                if (i != el)
                    pos_[col][row][i] = 0;
            changed = true;
        }
    }
    if (changed)
        checkSingles(row);
}

void Possibilities::exclude(int col, int row, int element) {
    if (!pos_[col][row][element - 1])
        return;
    pos_[col][row][element - 1] = 0;
    checkSingles(row);
}

void Possibilities::set(int col, int row, int element) {
    for (int i = 0; i < PUZZLE_SIZE; ++i)
        pos_[col][row][i] = (i == element - 1) ? static_cast<short>(element) : 0;
    for (int j = 0; j < PUZZLE_SIZE; ++j)
        if (j != col)
            pos_[j][row][element - 1] = 0;
    checkSingles(row);
}

bool Possibilities::isPossible(int col, int row, int element) const {
    return pos_[col][row][element - 1] == element;
}

bool Possibilities::isDefined(int col, int row) const {
    int solvedCnt = 0;
    int unsolvedCnt = 0;
    for (int i = 0; i < PUZZLE_SIZE; ++i) {
        if (!pos_[col][row][i])
            ++unsolvedCnt;
        else
            ++solvedCnt;
    }
    return unsolvedCnt == PUZZLE_SIZE - 1 && solvedCnt == 1;
}

int Possibilities::getDefined(int col, int row) const {
    for (int i = 0; i < PUZZLE_SIZE; ++i)
        if (pos_[col][row][i])
            return i + 1;
    return 0;
}

bool Possibilities::isSolved() const {
    for (int col = 0; col < PUZZLE_SIZE; ++col)
        for (int row = 0; row < PUZZLE_SIZE; ++row)
            if (!isDefined(col, row))
                return false;
    return true;
}

bool Possibilities::isValid(const SolvedPuzzle& puzzle) const {
    for (int row = 0; row < PUZZLE_SIZE; ++row)
        for (int col = 0; col < PUZZLE_SIZE; ++col)
            if (!isPossible(col, row, puzzle.cell[row][col]))
                return false;
    return true;
}

int Possibilities::getPosition(int row, int element) const {
    int cnt = 0;
    int last = -1;
    for (int i = 0; i < PUZZLE_SIZE; ++i) {
        if (pos_[i][row][element - 1] == element) {
            ++cnt;
            last = i;
        }
    }
    return cnt == 1 ? last : -1;
}

bool canSolve(const SolvedPuzzle& puzzle, const RuleList& rules) {
    Possibilities pos;
    bool changed = false;
    do {
        changed = false;
        for (const auto& rule : rules) {
            if (rule->apply(pos)) {
                changed = true;
                if (!pos.isValid(puzzle))
                    throw std::runtime_error("invalid possibilities after " + rule->text());
            }
        }
    } while (changed);
    return pos.isSolved();
}

void openInitial(Possibilities& possib, const RuleList& rules) {
    for (const auto& rule : rules) {
        if (rule->applyOnStart())
            rule->apply(possib);
    }
}

void countHints(const RuleList& rules, int& vert, int& horiz) {
    vert = 0;
    horiz = 0;
    for (const auto& rule : rules) {
        if (rule->show() == ShowOpt::Vert)
            ++vert;
        else if (rule->show() == ShowOpt::Horiz)
            ++horiz;
    }
}

void genPuzzle(SolvedPuzzle& puzzle, RuleList& rules, Random& rng) {
    rules.clear();
    for (int row = 0; row < PUZZLE_SIZE; ++row)
        shuffleRow(puzzle.cell[row]);
    genRules(puzzle, rules, rng);
    removeRules(puzzle, rules);
}

bool rowOk(int value) { return value >= 0 && value < PUZZLE_SIZE; }
bool thingOk(int value) { return value >= 1 && value <= PUZZLE_SIZE; }

std::unique_ptr<Rule> makeRule(const std::string& typeName, const int* body, int count) {
    if (typeName == "near" && count == 4 && rowOk(body[0]) && thingOk(body[1]) && rowOk(body[2]) && thingOk(body[3]))
        return std::make_unique<NearRule>(body[0], body[1], body[2], body[3]);
    if (typeName == "direction" && count == 4 && rowOk(body[0]) && thingOk(body[1]) && rowOk(body[2]) && thingOk(body[3]))
        return std::make_unique<DirectionRule>(body[0], body[1], body[2], body[3]);
    if (typeName == "open" && count == 3 && rowOk(body[0]) && rowOk(body[1]) && thingOk(body[2]))
        return std::make_unique<OpenRule>(body[0], body[1], body[2]);
    if (typeName == "under" && count == 4 && rowOk(body[0]) && thingOk(body[1]) && rowOk(body[2]) && thingOk(body[3]))
        return std::make_unique<UnderRule>(body[0], body[1], body[2], body[3]);
    if (typeName == "between" && count == 6 && rowOk(body[0]) && thingOk(body[1]) && rowOk(body[2]) && thingOk(body[3]) &&
        rowOk(body[4]) && thingOk(body[5]))
        return std::make_unique<BetweenRule>(body[0], body[1], body[2], body[3], body[4], body[5]);
    return nullptr;
}

PuzzleLogic::PuzzleLogic() = default;

void PuzzleLogic::adopt(SolvedPuzzle solved, RuleList rules) {
    solved_ = solved;
    savedSolved_ = solved;
    rules_ = std::move(rules);
    savedRules_.clear();
    for (const auto& rule : rules_)
        savedRules_.push_back(rule->clone());
    resetBoard();
    scoreEligible_ = true;
    elapsedMs_ = 0;
}

void PuzzleLogic::resetBoard() {
    possibilities_.reset();
    openInitial(possibilities_, rules_);
    horizontal_.clear();
    vertical_.clear();
    for (int i = 0; i < static_cast<int>(rules_.size()); ++i) {
        HintSlot slot;
        slot.ruleIndex = i;
        if (rules_[static_cast<size_t>(i)]->show() == ShowOpt::Horiz)
            horizontal_.push_back(slot);
        else if (rules_[static_cast<size_t>(i)]->show() == ShowOpt::Vert)
            vertical_.push_back(slot);
    }
    showHidden_ = false;
}

void PuzzleLogic::newGame(Random& rng) {
    SolvedPuzzle puzzle;
    RuleList rules;
    int vert = 0;
    int horiz = 0;
    do {
        rules.clear();
        genPuzzle(puzzle, rules, rng);
        countHints(rules, vert, horiz);
    } while (horiz > 24 || vert > 15);
    adopt(puzzle, std::move(rules));
}

void PuzzleLogic::restart() {
    solved_ = savedSolved_;
    rules_.clear();
    for (const auto& rule : savedRules_)
        rules_.push_back(rule->clone());
    resetBoard();
    elapsedMs_ = 0;
    scoreEligible_ = false;
}

bool PuzzleLogic::place(int col, int row, int element) {
    if (possibilities_.isDefined(col, row))
        return false;
    if (!possibilities_.isPossible(col, row, element))
        return false;
    possibilities_.set(col, row, element);
    return true;
}

bool PuzzleLogic::excludeMark(int col, int row, int element) {
    if (possibilities_.isDefined(col, row))
        return false;
    if (!possibilities_.isPossible(col, row, element))
        return false;
    possibilities_.exclude(col, row, element);
    return true;
}

bool PuzzleLogic::toggleHint(bool horizontal, int slot) {
    auto& list = horizontal ? horizontal_ : vertical_;
    if (slot < 0 || slot >= static_cast<int>(list.size()))
        return false;
    if (list[static_cast<size_t>(slot)].ruleIndex < 0)
        return false;
    list[static_cast<size_t>(slot)].hidden = !list[static_cast<size_t>(slot)].hidden;
    return true;
}

void PuzzleLogic::toggleShowHidden() { showHidden_ = !showHidden_; }

LogicSnapshot PuzzleLogic::capture() const {
    LogicSnapshot snap;
    snap.possibilities = possibilities_;
    snap.horizontal = horizontal_;
    snap.vertical = vertical_;
    snap.showHidden = showHidden_;
    return snap;
}

void PuzzleLogic::restore(const LogicSnapshot& snap) {
    possibilities_ = snap.possibilities;
    horizontal_ = snap.horizontal;
    vertical_ = snap.vertical;
    showHidden_ = snap.showHidden;
}

std::string PuzzleLogic::serialize(const std::string rowSets[PUZZLE_SIZE]) const {
    std::ostringstream out;
    out << "EINSTEIN1\n";
    for (int row = 0; row < PUZZLE_SIZE; ++row) {
        for (int col = 0; col < PUZZLE_SIZE; ++col) {
            if (col)
                out << ' ';
            out << solved_.cell[row][col];
        }
        out << '\n';
    }
    out << rules_.size() << '\n';
    for (const auto& rule : rules_) {
        out << rule->typeName() << ' ';
        rule->writeBody(out);
        out << '\n';
    }
    for (int row = 0; row < PUZZLE_SIZE; ++row)
        for (int col = 0; col < PUZZLE_SIZE; ++col)
            for (int el = 0; el < PUZZLE_SIZE; ++el)
                out << possibilities_.at(col, row, el) << (el + 1 == PUZZLE_SIZE ? '\n' : ' ');
    out << horizontal_.size() << '\n';
    for (const auto& slot : horizontal_)
        out << slot.ruleIndex << ' ' << (slot.hidden ? 1 : 0) << '\n';
    out << vertical_.size() << '\n';
    for (const auto& slot : vertical_)
        out << slot.ruleIndex << ' ' << (slot.hidden ? 1 : 0) << '\n';
    out << (showHidden_ ? 1 : 0) << ' ' << elapsedMs_ << ' ' << (scoreEligible_ ? 1 : 0) << '\n';
    for (int i = 0; i < PUZZLE_SIZE; ++i)
        out << rowSets[i] << '\n';
    return out.str();
}

bool PuzzleLogic::deserialize(const std::string& data, std::string rowSets[PUZZLE_SIZE], std::string& error) {
    std::istringstream in(data);
    std::string magic;
    if (!(in >> magic) || magic != "EINSTEIN1") {
        error = "This is not an Einstein Puzzle save.";
        return false;
    }
    SolvedPuzzle solved;
    for (int row = 0; row < PUZZLE_SIZE; ++row)
        for (int col = 0; col < PUZZLE_SIZE; ++col)
            if (!(in >> solved.cell[row][col])) {
                error = "The save is incomplete.";
                return false;
            }
    int ruleCount = 0;
    if (!(in >> ruleCount) || ruleCount < 0 || ruleCount > 80) {
        error = "The save has a bad rule list.";
        return false;
    }
    RuleList rules;
    for (int i = 0; i < ruleCount; ++i) {
        std::string type;
        if (!(in >> type)) {
            error = "A rule is missing.";
            return false;
        }
        int need = 4;
        if (type == "open")
            need = 3;
        else if (type == "between")
            need = 6;
        else if (type != "near" && type != "direction" && type != "under") {
            error = "Unknown rule type.";
            return false;
        }
        int body[6]{};
        for (int n = 0; n < need; ++n)
            if (!(in >> body[n])) {
                error = "A rule is truncated.";
                return false;
            }
        auto rule = makeRule(type, body, need);
        if (!rule) {
            error = "A rule could not be read.";
            return false;
        }
        rules.push_back(std::move(rule));
    }
    Possibilities poss;
    for (int row = 0; row < PUZZLE_SIZE; ++row)
        for (int col = 0; col < PUZZLE_SIZE; ++col)
            for (int el = 0; el < PUZZLE_SIZE; ++el) {
                int value = 0;
                if (!(in >> value) || (value != 0 && value != el + 1)) {
                    error = "The board is truncated.";
                    return false;
                }
                poss.setRaw(col, row, el, static_cast<short>(value));
            }
    for (int row = 0; row < PUZZLE_SIZE; ++row) {
        bool seen[PUZZLE_SIZE + 1]{};
        for (int col = 0; col < PUZZLE_SIZE; ++col) {
            const int value = solved.cell[row][col];
            if (value < 1 || value > PUZZLE_SIZE || seen[value]) {
                error = "The saved solution is not a puzzle.";
                return false;
            }
            seen[value] = true;
        }
    }
    int hCount = 0;
    int vCount = 0;
    if (!(in >> hCount) || hCount < 0 || hCount > 24) {
        error = "Hints are missing.";
        return false;
    }
    std::vector<HintSlot> horizontal;
    horizontal.reserve(static_cast<size_t>(hCount));
    for (int i = 0; i < hCount; ++i) {
        HintSlot slot;
        int hidden = 0;
        if (!(in >> slot.ruleIndex >> hidden) || slot.ruleIndex < 0 || slot.ruleIndex >= ruleCount ||
            rules[static_cast<size_t>(slot.ruleIndex)]->show() != ShowOpt::Horiz) {
            error = "A horizontal hint is truncated.";
            return false;
        }
        slot.hidden = hidden != 0;
        horizontal.push_back(slot);
    }
    if (!(in >> vCount) || vCount < 0 || vCount > 15) {
        error = "Vertical hints are missing.";
        return false;
    }
    std::vector<HintSlot> vertical;
    vertical.reserve(static_cast<size_t>(vCount));
    for (int i = 0; i < vCount; ++i) {
        HintSlot slot;
        int hidden = 0;
        if (!(in >> slot.ruleIndex >> hidden) || slot.ruleIndex < 0 || slot.ruleIndex >= ruleCount ||
            rules[static_cast<size_t>(slot.ruleIndex)]->show() != ShowOpt::Vert) {
            error = "A vertical hint is truncated.";
            return false;
        }
        slot.hidden = hidden != 0;
        vertical.push_back(slot);
    }
    int show = 0;
    int elapsed = 0;
    int eligible = 0;
    if (!(in >> show >> elapsed >> eligible) || elapsed < 0 || elapsed > 360000000) {
        error = "The save footer is missing.";
        return false;
    }
    auto safeSet = [](const std::string& id) {
        if (id.empty() || id.size() > 48)
            return false;
        for (unsigned char c : id) {
            if (std::isalnum(c) || c == '_' || c == '-' || c == ':')
                continue;
            return false;
        }
        const auto colon = id.find(':');
        if (colon != std::string::npos)
            return id.rfind("user:", 0) == 0 && id.find(':', 5) == std::string::npos && id.size() > 5;
        return true;
    };
    for (int i = 0; i < PUZZLE_SIZE; ++i) {
        if (!(in >> rowSets[i]) || !safeSet(rowSets[i])) {
            error = "Tile sets are missing.";
            return false;
        }
    }
    (void)eligible;
    solved_ = solved;
    savedSolved_ = solved;
    rules_ = std::move(rules);
    savedRules_.clear();
    for (const auto& rule : rules_)
        savedRules_.push_back(rule->clone());
    possibilities_ = poss;
    horizontal_ = std::move(horizontal);
    vertical_ = std::move(vertical);
    showHidden_ = show != 0;
    elapsedMs_ = elapsed;
    scoreEligible_ = false;
    return true;
}
