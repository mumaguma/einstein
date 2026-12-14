// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#include "engine.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

int fail(const std::string& message) {
    std::cerr << "FAIL: " << message << "\n";
    return 1;
}

bool minimal(const SolvedPuzzle& puzzle, const RuleList& rules) {
    if (!canSolve(puzzle, rules))
        return false;
    for (size_t i = 0; i < rules.size(); ++i) {
        RuleList without;
        without.reserve(rules.size() - 1);
        for (size_t j = 0; j < rules.size(); ++j) {
            if (j != i)
                without.push_back(rules[j]->clone());
        }
        if (canSolve(puzzle, without))
            return false;
    }
    return true;
}

} // namespace

int main() {
    std::srand(1);
    Random rng(1);

    Possibilities pos;
    pos.set(2, 0, 4);
    if (!pos.isDefined(2, 0) || pos.getDefined(2, 0) != 4)
        return fail("set did not define the cell");
    if (pos.isPossible(3, 0, 4))
        return fail("set did not clear the symbol from the rest of the row");
    if (!pos.isValid(SolvedPuzzle{})) {
        // empty solved puzzle is all zeros, which are not possible symbols; just a smoke path
    }

    constexpr int games = 8;
    for (int n = 0; n < games; ++n) {
        SolvedPuzzle puzzle;
        RuleList rules;
        int vert = 0;
        int horiz = 0;
        int guard = 0;
        do {
            rules.clear();
            genPuzzle(puzzle, rules, rng);
            countHints(rules, vert, horiz);
            if (++guard > 40)
                return fail("hint limits never settled");
        } while (horiz > 24 || vert > 15);

        if (!canSolve(puzzle, rules))
            return fail("generated puzzle is not solvable at game " + std::to_string(n));
        if (!minimal(puzzle, rules))
            return fail("generated puzzle is not minimal at game " + std::to_string(n));

        Possibilities board;
        openInitial(board, rules);
        if (!board.isValid(puzzle))
            return fail("opening move left the true solution impossible");

        PuzzleLogic logic;
        logic.newGame(rng);
        if (!logic.possibilities().isValid(logic.solved()))
            return fail("new game board rejects its solution");
        const int before = logic.horizontal().size() + logic.vertical().size();
        if (before < 1)
            return fail("new game has no hints");
    }

    PuzzleLogic roundTrip;
    roundTrip.newGame(rng);
    std::string sets[PUZZLE_SIZE] = {"digits", "letters", "roman", "dice", "colors", "operators"};
    const std::string blob = roundTrip.serialize(sets);
    PuzzleLogic loaded;
    std::string loadedSets[PUZZLE_SIZE];
    std::string error;
    if (!loaded.deserialize(blob, loadedSets, error))
        return fail(error);
    if (loaded.scoreEligible())
        return fail("a loaded game must be ineligible for the hall of fame");
    for (int row = 0; row < PUZZLE_SIZE; ++row)
        for (int col = 0; col < PUZZLE_SIZE; ++col)
            if (loaded.solved().cell[row][col] != roundTrip.solved().cell[row][col])
                return fail("save did not keep the solution");

    PuzzleLogic rejected;
    std::string rejectedSets[PUZZLE_SIZE];
    std::string rejectedError;
    std::string bomb = "EINSTEIN1\n";
    for (int row = 0; row < PUZZLE_SIZE; ++row) {
        for (int col = 0; col < PUZZLE_SIZE; ++col)
            bomb += std::to_string((col + row) % PUZZLE_SIZE + 1) + " ";
        bomb += "\n";
    }
    bomb += "1\nnear 0 1 1 2\n";
    for (int i = 0; i < PUZZLE_SIZE * PUZZLE_SIZE * PUZZLE_SIZE; ++i)
        bomb += "0 ";
    bomb += "\n1000000\n";
    if (rejected.deserialize(bomb, rejectedSets, rejectedError))
        return fail("an oversized hint list was accepted");
    bomb = "EINSTEIN1\n";
    for (int row = 0; row < PUZZLE_SIZE; ++row) {
        for (int col = 0; col < PUZZLE_SIZE; ++col)
            bomb += std::to_string((col + row) % PUZZLE_SIZE + 1) + " ";
        bomb += "\n";
    }
    bomb += "0\n";
    for (int i = 0; i < PUZZLE_SIZE * PUZZLE_SIZE * PUZZLE_SIZE; ++i)
        bomb += "0 ";
    bomb += "\n0\n0\n0 0 0\n..\\\\evil\n";
    if (rejected.deserialize(bomb, rejectedSets, rejectedError))
        return fail("a save with a path-like set name was accepted");

    std::cout << "ok " << games << " puzzles\n";
    return 0;
}
