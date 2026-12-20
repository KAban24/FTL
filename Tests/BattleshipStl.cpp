#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

namespace battleship {

using Size = std::size_t;
using Uint8 = std::uint8_t;
using Uint32 = std::uint32_t;
using Uint64 = std::uint64_t;

inline constexpr Size kBoardSize = 10;
inline constexpr Size kCellCount = kBoardSize * kBoardSize;
inline constexpr Size kFleetSize = 5;
inline constexpr Size kMaxShipLength = 5;
inline constexpr Size kTotalShipCells = 17;

inline constexpr const char* kShipNames[kFleetSize] = {
    "Carrier", "Battleship", "Cruiser", "Submarine", "Destroyer"};
inline constexpr Size kShipLengths[kFleetSize] = {5, 4, 3, 3, 2};

enum class ShotResult : Uint8 { Invalid = 0, Miss = 1, Hit = 2, Sunk = 3 };
enum class ShotMark : Uint8 { None = 0, Miss = 1, Hit = 2, Sunk = 3 };
enum class GameStatus : Uint8 { Playing = 0, PlayerWon = 1, EnemyWon = 2 };

struct ShotOutcome {
    ShotResult Result = ShotResult::Invalid;
    Size ShipIndex = kFleetSize;
};

struct RoundReport {
    ShotOutcome PlayerShot;
    bool EnemyActed = false;
    Size EnemyX = 0;
    Size EnemyY = 0;
    ShotOutcome EnemyShot;
};

const char* ShipName(Size index) {
    return index < kFleetSize ? kShipNames[index] : "Unknown";
}

const char* StatusName(GameStatus status) {
    switch (status) {
        case GameStatus::PlayerWon: return "victory";
        case GameStatus::EnemyWon: return "defeat";
        case GameStatus::Playing: break;
    }
    return "playing";
}

bool IsHitResult(ShotResult result) {
    return result == ShotResult::Hit || result == ShotResult::Sunk;
}

class Rng {
public:
    explicit Rng(Uint64 seed = 0u) : engine_(seed) {}

    void Seed(Uint64 seed) {
        engine_.seed(seed);
    }

    Uint32 NextU32() {
        return static_cast<Uint32>(engine_() >> 32u);
    }

    Uint32 RangeU32(Uint32 low, Uint32 high) {
        if (low >= high) {
            return low;
        }
        std::uniform_int_distribution<Uint32> distribution(low, high);
        return distribution(engine_);
    }

    Uint32 BoundedU32(Uint32 bound) {
        if (bound == 0u) {
            return 0u;
        }
        std::uniform_int_distribution<Uint32> distribution(0u, bound - 1u);
        return distribution(engine_);
    }

private:
    std::mt19937_64 engine_;
};

struct Grid {
    std::array<Uint8, kCellCount> Ships{};
    std::array<ShotMark, kCellCount> Marks{};

    static constexpr Size Index(Size x, Size y) {
        return y * kBoardSize + x;
    }

    static constexpr bool InBounds(Size x, Size y) {
        return x < kBoardSize && y < kBoardSize;
    }

    void Clear() {
        Ships.fill(0u);
        Marks.fill(ShotMark::None);
    }

    bool IsValid() const {
        return std::all_of(Ships.begin(), Ships.end(),
                           [](Uint8 value) { return value <= kFleetSize; }) &&
               std::all_of(Marks.begin(), Marks.end(), [](ShotMark mark) {
                   return static_cast<Uint8>(mark) <=
                          static_cast<Uint8>(ShotMark::Sunk);
               });
    }
};

struct Ship {
    Size Length = 0;
    Size Hits = 0;
    std::array<Size, kMaxShipLength> Cells{};

    bool Sunk() const {
        return Length > 0u && Hits >= Length;
    }

    bool IsValid() const {
        if (Length == 0u || Length > kMaxShipLength || Hits > Length) {
            return false;
        }
        for (Size i = 0; i < Length; ++i) {
            if (Cells[i] >= kCellCount) {
                return false;
            }
            for (Size j = i + 1u; j < Length; ++j) {
                if (Cells[i] == Cells[j]) {
                    return false;
                }
            }
        }
        return true;
    }
};

class Fleet {
public:
    Fleet() {
        ships_.reserve(kFleetSize);
    }

    bool Reset() {
        ships_.clear();
        for (Size i = 0; i < kFleetSize; ++i) {
            Ship ship;
            ship.Length = kShipLengths[i];
            ships_.push_back(ship);
        }
        return ships_.size() == kFleetSize;
    }

    Size Count() const {
        return ships_.size();
    }

    Ship& operator[](Size index) {
        return ships_[index];
    }

    const Ship& operator[](Size index) const {
        return ships_[index];
    }

    bool AllSunk() const {
        if (ships_.size() != kFleetSize) {
            return false;
        }
        return std::all_of(ships_.begin(), ships_.end(),
                           [](const Ship& ship) { return ship.Sunk(); });
    }

    bool IsValid() const {
        if (ships_.size() != kFleetSize) {
            return false;
        }
        for (Size i = 0; i < kFleetSize; ++i) {
            if (ships_[i].Length != kShipLengths[i] || !ships_[i].IsValid()) {
                return false;
            }
            for (Size j = i + 1u; j < kFleetSize; ++j) {
                for (Size a = 0; a < ships_[i].Length; ++a) {
                    for (Size b = 0; b < ships_[j].Length; ++b) {
                        if (ships_[i].Cells[a] == ships_[j].Cells[b]) {
                            return false;
                        }
                    }
                }
            }
        }
        return true;
    }

private:
    std::vector<Ship> ships_;
};

struct Board {
    Grid Cells;
    Fleet Ships;

    bool CanPlace(Size length, Size x, Size y, bool horizontal) const {
        for (Size c = 0; c < length; ++c) {
            const Size cx = x + (horizontal ? c : 0u);
            const Size cy = y + (horizontal ? 0u : c);
            if (!Grid::InBounds(cx, cy)) {
                return false;
            }
            if (Cells.Ships[Grid::Index(cx, cy)] != 0u) {
                return false;
            }
        }
        return true;
    }

    void CommitShip(Size shipIndex, Size x, Size y, bool horizontal) {
        Ship& ship = Ships[shipIndex];
        for (Size c = 0; c < ship.Length; ++c) {
            const Size cx = x + (horizontal ? c : 0u);
            const Size cy = y + (horizontal ? 0u : c);
            const Size index = Grid::Index(cx, cy);
            Cells.Ships[index] = static_cast<Uint8>(shipIndex + 1u);
            ship.Cells[c] = index;
        }
    }

    bool PlaceFleet(Rng& rng) {
        for (Size shipIndex = 0; shipIndex < Ships.Count(); ++shipIndex) {
            const Size length = Ships[shipIndex].Length;
            bool placed = false;
            for (Size attempt = 0; attempt < 256u && !placed; ++attempt) {
                const bool horizontal = (rng.NextU32() & 1u) != 0u;
                const Size maxX = horizontal ? kBoardSize - length : kBoardSize;
                const Size maxY = horizontal ? kBoardSize : kBoardSize - length;
                const Size x = static_cast<Size>(rng.RangeU32(
                    0u, static_cast<Uint32>(maxX - 1u)));
                const Size y = static_cast<Size>(rng.RangeU32(
                    0u, static_cast<Uint32>(maxY - 1u)));
                if (CanPlace(length, x, y, horizontal)) {
                    CommitShip(shipIndex, x, y, horizontal);
                    placed = true;
                }
            }
            if (!placed) {
                for (Size orientation = 0; orientation < 2u && !placed; ++orientation) {
                    const bool horizontal = orientation == 0u;
                    const Size maxX = horizontal ? kBoardSize - length : kBoardSize;
                    const Size maxY = horizontal ? kBoardSize : kBoardSize - length;
                    for (Size y = 0; y < maxY && !placed; ++y) {
                        for (Size x = 0; x < maxX && !placed; ++x) {
                            if (CanPlace(length, x, y, horizontal)) {
                                CommitShip(shipIndex, x, y, horizontal);
                                placed = true;
                            }
                        }
                    }
                }
            }
            if (!placed) {
                return false;
            }
        }
        return true;
    }

    bool Reset(Rng& rng) {
        Cells.Clear();
        if (!Ships.Reset()) {
            return false;
        }
        return PlaceFleet(rng);
    }

    ShotOutcome Fire(Size x, Size y) {
        ShotOutcome outcome;
        if (!Grid::InBounds(x, y)) {
            return outcome;
        }
        const Size index = Grid::Index(x, y);
        if (Cells.Marks[index] != ShotMark::None) {
            return outcome;
        }
        const Uint8 shipCell = Cells.Ships[index];
        if (shipCell == 0u) {
            Cells.Marks[index] = ShotMark::Miss;
            outcome.Result = ShotResult::Miss;
            return outcome;
        }
        const Size shipIndex = static_cast<Size>(shipCell - 1u);
        Ship& ship = Ships[shipIndex];
        ++ship.Hits;
        outcome.ShipIndex = shipIndex;
        if (ship.Sunk()) {
            outcome.Result = ShotResult::Sunk;
            for (Size c = 0; c < ship.Length; ++c) {
                Cells.Marks[ship.Cells[c]] = ShotMark::Sunk;
            }
        } else {
            outcome.Result = ShotResult::Hit;
            Cells.Marks[index] = ShotMark::Hit;
        }
        return outcome;
    }

    bool IsValid() const {
        if (!Cells.IsValid() || !Ships.IsValid()) {
            return false;
        }
        Size occupied = 0;
        Size expected = 0;
        for (Size s = 0; s < kFleetSize; ++s) {
            const Ship& ship = Ships[s];
            expected += ship.Length;
            for (Size c = 0; c < ship.Length; ++c) {
                if (Cells.Ships[ship.Cells[c]] !=
                    static_cast<Uint8>(s + 1u)) {
                    return false;
                }
            }
        }
        for (Size i = 0; i < kCellCount; ++i) {
            if (Cells.Ships[i] != 0u) {
                ++occupied;
                const Size shipIndex =
                    static_cast<Size>(Cells.Ships[i] - 1u);
                if (shipIndex >= kFleetSize) {
                    return false;
                }
                const Ship& ship = Ships[shipIndex];
                bool found = false;
                for (Size c = 0; c < ship.Length; ++c) {
                    if (ship.Cells[c] == i) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    return false;
                }
            }
        }
        return occupied == expected && expected == kTotalShipCells;
    }
};

struct Hunter {
    std::array<Size, kCellCount> Queue{};
    std::array<Uint8, kCellCount> Queued{};
    Size Head = 0;
    Size Tail = 0;

    void Clear() {
        Head = 0;
        Tail = 0;
        Queued.fill(0u);
    }

    bool Enqueue(Size index) {
        if (index >= kCellCount || Queued[index] != 0u || Tail >= kCellCount) {
            return false;
        }
        Queued[index] = 1u;
        Queue[Tail++] = index;
        return true;
    }

    bool Pop(Size* out) {
        if (out == nullptr || Head >= Tail) {
            return false;
        }
        *out = Queue[Head++];
        if (Head == Tail) {
            Head = 0;
            Tail = 0;
        }
        return true;
    }
};

Size ChooseRandomUnshot(const Grid& grid, Rng& rng) {
    for (Size attempt = 0; attempt < kCellCount; ++attempt) {
        const Size index = static_cast<Size>(
            rng.BoundedU32(static_cast<Uint32>(kCellCount)));
        if (grid.Marks[index] == ShotMark::None) {
            return index;
        }
    }
    for (Size i = 0; i < kCellCount; ++i) {
        if (grid.Marks[i] == ShotMark::None) {
            return i;
        }
    }
    return kCellCount;
}

Size ChooseTarget(Hunter& hunter, const Grid& grid, Rng& rng) {
    Size index = kCellCount;
    while (hunter.Pop(&index)) {
        if (index < kCellCount && grid.Marks[index] == ShotMark::None) {
            return index;
        }
    }
    return ChooseRandomUnshot(grid, rng);
}

void TryEnqueueNeighbor(Hunter& hunter, const Grid& grid, Size index) {
    if (index < kCellCount && grid.Marks[index] == ShotMark::None) {
        (void)hunter.Enqueue(index);
    }
}

void EnqueueNeighbors(Hunter& hunter, const Grid& grid, Size index) {
    const Size x = index % kBoardSize;
    const Size y = index / kBoardSize;
    if (x > 0u) {
        TryEnqueueNeighbor(hunter, grid, index - 1u);
    }
    if (x + 1u < kBoardSize) {
        TryEnqueueNeighbor(hunter, grid, index + 1u);
    }
    if (y > 0u) {
        TryEnqueueNeighbor(hunter, grid, index - kBoardSize);
    }
    if (y + 1u < kBoardSize) {
        TryEnqueueNeighbor(hunter, grid, index + kBoardSize);
    }
}

void UpdateHunter(Hunter& hunter, const Grid& grid, Size index,
                  ShotOutcome outcome) {
    if (outcome.Result == ShotResult::Hit) {
        EnqueueNeighbors(hunter, grid, index);
    } else if (outcome.Result == ShotResult::Sunk) {
        hunter.Clear();
    }
}

class Game {
public:
    explicit Game(Uint64 seed) {
        (void)Reset(seed);
    }

    bool Reset(Uint64 seed) {
        placementRng_.Seed(seed ^ 0x9e3779b97f4a7c15ull);
        playerRng_.Seed(seed ^ 0xbf58476d1ce4e5b9ull);
        enemyRng_.Seed(seed ^ 0x94d049bb133111ebull);
        if (!playerBoard_.Reset(placementRng_)) {
            return false;
        }
        if (!enemyBoard_.Reset(placementRng_)) {
            return false;
        }
        playerHunter_.Clear();
        enemyHunter_.Clear();
        playerShots_ = 0;
        playerHits_ = 0;
        enemyShots_ = 0;
        enemyHits_ = 0;
        turns_ = 0;
        status_ = GameStatus::Playing;
        return IsValid();
    }

    RoundReport PlayerFire(Size x, Size y) {
        RoundReport report;
        if (status_ != GameStatus::Playing) {
            return report;
        }
        report.PlayerShot = enemyBoard_.Fire(x, y);
        if (report.PlayerShot.Result == ShotResult::Invalid) {
            return report;
        }
        ++playerShots_;
        ++turns_;
        if (IsHitResult(report.PlayerShot.Result)) {
            ++playerHits_;
        }
        UpdateHunter(playerHunter_, enemyBoard_.Cells, Grid::Index(x, y),
                     report.PlayerShot);
        if (enemyBoard_.Ships.AllSunk()) {
            status_ = GameStatus::PlayerWon;
            return report;
        }
        EnemyTurn(report);
        return report;
    }

    bool AutoPlayerTurn() {
        if (status_ != GameStatus::Playing) {
            return false;
        }
        const Size index = ChooseTarget(
            playerHunter_, enemyBoard_.Cells, playerRng_);
        if (index >= kCellCount) {
            return false;
        }
        const RoundReport report = PlayerFire(
            index % kBoardSize, index / kBoardSize);
        return report.PlayerShot.Result != ShotResult::Invalid;
    }

    bool IsValid() const {
        if (!playerBoard_.IsValid() || !enemyBoard_.IsValid()) {
            return false;
        }
        if (static_cast<Uint8>(status_) > static_cast<Uint8>(GameStatus::EnemyWon)) {
            return false;
        }
        if (playerHits_ > playerShots_ || enemyHits_ > enemyShots_) {
            return false;
        }
        if (enemyShots_ > turns_ || turns_ > playerShots_) {
            return false;
        }
        const bool playerSunk = playerBoard_.Ships.AllSunk();
        const bool enemySunk = enemyBoard_.Ships.AllSunk();
        if (status_ == GameStatus::Playing) {
            return !playerSunk && !enemySunk;
        }
        if (status_ == GameStatus::PlayerWon) {
            return enemySunk;
        }
        return playerSunk;
    }

    GameStatus Status() const { return status_; }
    Size PlayerShots() const { return playerShots_; }
    Size PlayerHits() const { return playerHits_; }
    Size EnemyShots() const { return enemyShots_; }
    Size EnemyHits() const { return enemyHits_; }
    Size Turns() const { return turns_; }

private:
    void EnemyTurn(RoundReport& report) {
        if (status_ != GameStatus::Playing) {
            return;
        }
        const Size index = ChooseTarget(
            enemyHunter_, playerBoard_.Cells, enemyRng_);
        if (index >= kCellCount) {
            return;
        }
        report.EnemyActed = true;
        report.EnemyX = index % kBoardSize;
        report.EnemyY = index / kBoardSize;
        report.EnemyShot = playerBoard_.Fire(report.EnemyX, report.EnemyY);
        if (report.EnemyShot.Result == ShotResult::Invalid) {
            return;
        }
        ++enemyShots_;
        if (IsHitResult(report.EnemyShot.Result)) {
            ++enemyHits_;
        }
        UpdateHunter(enemyHunter_, playerBoard_.Cells, index,
                     report.EnemyShot);
        if (playerBoard_.Ships.AllSunk()) {
            status_ = GameStatus::EnemyWon;
        }
    }

    Rng placementRng_;
    Rng playerRng_;
    Rng enemyRng_;
    Board playerBoard_;
    Board enemyBoard_;
    Hunter playerHunter_;
    Hunter enemyHunter_;
    Size playerShots_ = 0;
    Size playerHits_ = 0;
    Size enemyShots_ = 0;
    Size enemyHits_ = 0;
    Size turns_ = 0;
    GameStatus status_ = GameStatus::Playing;
};

bool ParseCount(const char* text, Uint64* out) {
    if (text == nullptr || out == nullptr || *text == '\0') {
        return false;
    }
    Uint64 value = 0;
    const Uint64 maximum = ~static_cast<Uint64>(0u);
    for (const char* cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9') {
            return false;
        }
        const Uint64 digit = static_cast<Uint64>(*cursor - '0');
        if (value > (maximum - digit) / 10u) {
            return false;
        }
        value = value * 10u + digit;
    }
    *out = value;
    return true;
}

int RunSmoke() {
    static constexpr Uint64 kSeeds[] = {20261220ull, 1337ull, 424242ull};
    std::printf("BattleshipStl smoke: 3 deterministic autoplay games\n");
    for (Size i = 0; i < sizeof(kSeeds) / sizeof(kSeeds[0]); ++i) {
        Game game(kSeeds[i]);
        if (!game.IsValid()) {
            std::printf("FAIL reset invariant seed %llu\n",
                        static_cast<unsigned long long>(kSeeds[i]));
            return 1;
        }
        Size guard = 0;
        while (game.Status() == GameStatus::Playing) {
            if (!game.AutoPlayerTurn() || ++guard > 300u) {
                std::printf("FAIL autoplay seed %llu\n",
                            static_cast<unsigned long long>(kSeeds[i]));
                return 1;
            }
        }
        if (!game.IsValid()) {
            std::printf("FAIL final invariant seed %llu\n",
                        static_cast<unsigned long long>(kSeeds[i]));
            return 1;
        }
        std::printf(
            "seed %llu result %s turns %zu player_shots %zu player_hits %zu "
            "enemy_shots %zu enemy_hits %zu\n",
            static_cast<unsigned long long>(kSeeds[i]),
            StatusName(game.Status()), game.Turns(), game.PlayerShots(),
            game.PlayerHits(), game.EnemyShots(), game.EnemyHits());
    }
    std::printf("smoke ok\n");
    return 0;
}

int RunBench(Uint64 games) {
    if (games == 0u) {
        std::printf("bench requires N > 0\n");
        return 1;
    }
    Game game(0u);
    if (!game.IsValid()) {
        std::printf("bench init invariant failed\n");
        return 1;
    }
    Uint64 totalShots = 0;
    Uint64 totalTurns = 0;
    Uint64 totalHits = 0;
    Uint64 playerWins = 0;
    const auto startTime = std::chrono::steady_clock::now();
    for (Uint64 g = 0; g < games; ++g) {
        const Uint64 seed = 0xb4771e5a1ull ^ (g * 0x9e3779b97f4a7c15ull);
        if (!game.Reset(seed)) {
            return 1;
        }
        Size guard = 0;
        while (game.Status() == GameStatus::Playing) {
            if (!game.AutoPlayerTurn() || ++guard > 300u) {
                return 1;
            }
        }
        totalShots += static_cast<Uint64>(game.PlayerShots() +
                                          game.EnemyShots());
        totalTurns += static_cast<Uint64>(game.Turns());
        totalHits += static_cast<Uint64>(game.PlayerHits() +
                                         game.EnemyHits());
        if (game.Status() == GameStatus::PlayerWon) {
            ++playerWins;
        }
    }
    const Uint64 elapsedNs = static_cast<Uint64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - startTime)
            .count());
    const Uint64 divisorShots = totalShots > 0u ? totalShots : 1u;
    const Uint64 divisorTurns = totalTurns > 0u ? totalTurns : 1u;
    std::printf("BENCH games %llu shots %llu turns %llu hits %llu "
                "player_wins %llu\n",
                static_cast<unsigned long long>(games),
                static_cast<unsigned long long>(totalShots),
                static_cast<unsigned long long>(totalTurns),
                static_cast<unsigned long long>(totalHits),
                static_cast<unsigned long long>(playerWins));
    std::printf("TIME elapsed_ns %llu ns_per_game %llu ns_per_shot %llu "
                "ns_per_turn %llu\n",
                static_cast<unsigned long long>(elapsedNs),
                static_cast<unsigned long long>(elapsedNs / games),
                static_cast<unsigned long long>(elapsedNs / divisorShots),
                static_cast<unsigned long long>(elapsedNs / divisorTurns));
    return 0;
}

} // namespace battleship

int main(int argc, char** argv) {
    if (argc >= 2) {
        const char* mode = argv[1];
        if (std::strcmp(mode, "--smoke") == 0) {
            return battleship::RunSmoke();
        }
        if (std::strcmp(mode, "--bench") == 0) {
            if (argc != 3) {
                std::printf("Usage: battleship_stl --bench N\n");
                return 2;
            }
            battleship::Uint64 count = 0;
            if (!battleship::ParseCount(argv[2], &count)) {
                std::printf("Invalid bench count.\n");
                return 2;
            }
            return battleship::RunBench(count);
        }
        if (std::strcmp(mode, "--help") == 0) {
            std::printf("Usage: battleship_stl [--smoke | --bench N]\n");
            return 0;
        }
        std::printf("Unknown option.\n");
        return 2;
    }
    std::printf("Usage: battleship_stl [--smoke | --bench N]\n");
    return 2;
}
