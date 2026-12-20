#include "ftl.hpp"

namespace battleship {

using ftl::Size;
using ftl::Uint8;
using ftl::Uint32;
using ftl::Uint64;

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

const char* ShipName(Size index) noexcept {
    return index < kFleetSize ? kShipNames[index] : "Unknown";
}

const char* ResultName(ShotResult result) noexcept {
    switch (result) {
        case ShotResult::Miss: return "miss";
        case ShotResult::Hit: return "hit";
        case ShotResult::Sunk: return "sunk";
        case ShotResult::Invalid: break;
    }
    return "invalid";
}

const char* StatusName(GameStatus status) noexcept {
    switch (status) {
        case GameStatus::PlayerWon: return "victory";
        case GameStatus::EnemyWon: return "defeat";
        case GameStatus::Playing: break;
    }
    return "playing";
}

bool IsHitResult(ShotResult result) noexcept {
    return result == ShotResult::Hit || result == ShotResult::Sunk;
}

struct Grid {
    Uint8 Ships[kCellCount] = {};
    ShotMark Marks[kCellCount] = {};

    static constexpr Size Index(Size x, Size y) noexcept {
        return y * kBoardSize + x;
    }

    static constexpr bool InBounds(Size x, Size y) noexcept {
        return x < kBoardSize && y < kBoardSize;
    }

    void Clear() noexcept {
        for (Size i = 0; i < kCellCount; ++i) {
            Ships[i] = 0u;
            Marks[i] = ShotMark::None;
        }
    }

    bool IsValid() const noexcept {
        for (Size i = 0; i < kCellCount; ++i) {
            if (Ships[i] > kFleetSize) {
                return false;
            }
            const Uint8 mark = static_cast<Uint8>(Marks[i]);
            if (mark > static_cast<Uint8>(ShotMark::Sunk)) {
                return false;
            }
        }
        return true;
    }
};

struct Ship {
    Size Length = 0;
    Size Hits = 0;
    Size Cells[kMaxShipLength] = {};

    bool Sunk() const noexcept {
        return Length > 0u && Hits >= Length;
    }

    bool IsValid() const noexcept {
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
    Fleet() noexcept {
        (void)Ships_.reserve(kFleetSize);
    }

    bool Reset() noexcept {
        Ships_.clear();
        for (Size i = 0; i < kFleetSize; ++i) {
            Ship ship;
            ship.Length = kShipLengths[i];
            if (!Ships_.push_back(ship)) {
                return false;
            }
        }
        return Ships_.size() == kFleetSize;
    }

    Size Count() const noexcept {
        return Ships_.size();
    }

    Ship& operator[](Size index) noexcept {
        return Ships_[index];
    }

    const Ship& operator[](Size index) const noexcept {
        return Ships_[index];
    }

    bool AllSunk() const noexcept {
        if (Ships_.size() != kFleetSize) {
            return false;
        }
        for (Size i = 0; i < kFleetSize; ++i) {
            if (!Ships_[i].Sunk()) {
                return false;
            }
        }
        return true;
    }

    bool IsValid() const noexcept {
        if (Ships_.size() != kFleetSize) {
            return false;
        }
        for (Size i = 0; i < kFleetSize; ++i) {
            if (Ships_[i].Length != kShipLengths[i] || !Ships_[i].IsValid()) {
                return false;
            }
            for (Size j = i + 1u; j < kFleetSize; ++j) {
                for (Size a = 0; a < Ships_[i].Length; ++a) {
                    for (Size b = 0; b < Ships_[j].Length; ++b) {
                        if (Ships_[i].Cells[a] == Ships_[j].Cells[b]) {
                            return false;
                        }
                    }
                }
            }
        }
        return true;
    }

private:
    ftl::vector<Ship> Ships_;
};

struct Board {
    Grid Cells;
    Fleet Ships;

    bool CanPlace(Size length, Size x, Size y, bool horizontal) const noexcept {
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

    void CommitShip(Size shipIndex, Size x, Size y, bool horizontal) noexcept {
        Ship& ship = Ships[shipIndex];
        for (Size c = 0; c < ship.Length; ++c) {
            const Size cx = x + (horizontal ? c : 0u);
            const Size cy = y + (horizontal ? 0u : c);
            const Size index = Grid::Index(cx, cy);
            Cells.Ships[index] = static_cast<Uint8>(shipIndex + 1u);
            ship.Cells[c] = index;
        }
    }

    bool PlaceFleet(ftl::random::Random& rng) noexcept {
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

    bool Reset(ftl::random::Random& rng) noexcept {
        Cells.Clear();
        if (!Ships.Reset()) {
            return false;
        }
        return PlaceFleet(rng);
    }

    ShotOutcome Fire(Size x, Size y) noexcept {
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

    bool IsValid() const noexcept {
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
    Size Queue[kCellCount] = {};
    Uint8 Queued[kCellCount] = {};
    Size Head = 0;
    Size Tail = 0;

    void Clear() noexcept {
        Head = 0;
        Tail = 0;
        for (Size i = 0; i < kCellCount; ++i) {
            Queued[i] = 0u;
        }
    }

    bool Enqueue(Size index) noexcept {
        if (index >= kCellCount || Queued[index] != 0u || Tail >= kCellCount) {
            return false;
        }
        Queued[index] = 1u;
        Queue[Tail++] = index;
        return true;
    }

    bool Pop(Size* out) noexcept {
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

Size ChooseRandomUnshot(const Grid& grid, ftl::random::Random& rng) noexcept {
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

Size ChooseTarget(Hunter& hunter, const Grid& grid,
                  ftl::random::Random& rng) noexcept {
    Size index = kCellCount;
    while (hunter.Pop(&index)) {
        if (index < kCellCount && grid.Marks[index] == ShotMark::None) {
            return index;
        }
    }
    return ChooseRandomUnshot(grid, rng);
}

void TryEnqueueNeighbor(Hunter& hunter, const Grid& grid,
                        Size index) noexcept {
    if (index < kCellCount && grid.Marks[index] == ShotMark::None) {
        (void)hunter.Enqueue(index);
    }
}

void EnqueueNeighbors(Hunter& hunter, const Grid& grid,
                      Size index) noexcept {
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
                  ShotOutcome outcome) noexcept {
    if (outcome.Result == ShotResult::Hit) {
        EnqueueNeighbors(hunter, grid, index);
    } else if (outcome.Result == ShotResult::Sunk) {
        hunter.Clear();
    }
}

class Game {
public:
    explicit Game(Uint64 seed) noexcept {
        (void)Reset(seed);
    }

    bool Reset(Uint64 seed) noexcept {
        PlacementRng_.Seed(seed ^ 0x9e3779b97f4a7c15ull);
        PlayerRng_.Seed(seed ^ 0xbf58476d1ce4e5b9ull);
        EnemyRng_.Seed(seed ^ 0x94d049bb133111ebull);
        if (!PlayerBoard_.Reset(PlacementRng_)) {
            return false;
        }
        if (!EnemyBoard_.Reset(PlacementRng_)) {
            return false;
        }
        PlayerHunter_.Clear();
        EnemyHunter_.Clear();
        PlayerShots_ = 0;
        PlayerHits_ = 0;
        EnemyShots_ = 0;
        EnemyHits_ = 0;
        Turns_ = 0;
        Status_ = GameStatus::Playing;
        return IsValid();
    }

    RoundReport PlayerFire(Size x, Size y) noexcept {
        RoundReport report;
        if (Status_ != GameStatus::Playing) {
            return report;
        }
        report.PlayerShot = EnemyBoard_.Fire(x, y);
        if (report.PlayerShot.Result == ShotResult::Invalid) {
            return report;
        }
        ++PlayerShots_;
        ++Turns_;
        if (IsHitResult(report.PlayerShot.Result)) {
            ++PlayerHits_;
        }
        UpdateHunter(PlayerHunter_, EnemyBoard_.Cells,
                     Grid::Index(x, y), report.PlayerShot);
        if (EnemyBoard_.Ships.AllSunk()) {
            Status_ = GameStatus::PlayerWon;
            return report;
        }
        EnemyTurn(report);
        return report;
    }

    bool AutoPlayerTurn() noexcept {
        if (Status_ != GameStatus::Playing) {
            return false;
        }
        const Size index = ChooseTarget(
            PlayerHunter_, EnemyBoard_.Cells, PlayerRng_);
        if (index >= kCellCount) {
            return false;
        }
        const RoundReport report = PlayerFire(
            index % kBoardSize, index / kBoardSize);
        return report.PlayerShot.Result != ShotResult::Invalid;
    }

    bool IsValid() const noexcept {
        if (!PlayerBoard_.IsValid() || !EnemyBoard_.IsValid()) {
            return false;
        }
        if (static_cast<Uint8>(Status_) > static_cast<Uint8>(GameStatus::EnemyWon)) {
            return false;
        }
        if (PlayerHits_ > PlayerShots_ || EnemyHits_ > EnemyShots_) {
            return false;
        }
        if (EnemyShots_ > Turns_ || Turns_ > PlayerShots_) {
            return false;
        }
        const bool playerSunk = PlayerBoard_.Ships.AllSunk();
        const bool enemySunk = EnemyBoard_.Ships.AllSunk();
        if (Status_ == GameStatus::Playing) {
            return !playerSunk && !enemySunk;
        }
        if (Status_ == GameStatus::PlayerWon) {
            return enemySunk;
        }
        return playerSunk;
    }

    const Board& PlayerBoard() const noexcept { return PlayerBoard_; }
    const Board& EnemyBoard() const noexcept { return EnemyBoard_; }
    GameStatus Status() const noexcept { return Status_; }
    Size PlayerShots() const noexcept { return PlayerShots_; }
    Size PlayerHits() const noexcept { return PlayerHits_; }
    Size EnemyShots() const noexcept { return EnemyShots_; }
    Size EnemyHits() const noexcept { return EnemyHits_; }
    Size Turns() const noexcept { return Turns_; }

private:
    void EnemyTurn(RoundReport& report) noexcept {
        if (Status_ != GameStatus::Playing) {
            return;
        }
        const Size index = ChooseTarget(
            EnemyHunter_, PlayerBoard_.Cells, EnemyRng_);
        if (index >= kCellCount) {
            return;
        }
        report.EnemyActed = true;
        report.EnemyX = index % kBoardSize;
        report.EnemyY = index / kBoardSize;
        report.EnemyShot = PlayerBoard_.Fire(report.EnemyX, report.EnemyY);
        if (report.EnemyShot.Result == ShotResult::Invalid) {
            return;
        }
        ++EnemyShots_;
        if (IsHitResult(report.EnemyShot.Result)) {
            ++EnemyHits_;
        }
        UpdateHunter(EnemyHunter_, PlayerBoard_.Cells, index,
                     report.EnemyShot);
        if (PlayerBoard_.Ships.AllSunk()) {
            Status_ = GameStatus::EnemyWon;
        }
    }

    ftl::random::Random PlacementRng_;
    ftl::random::Random PlayerRng_;
    ftl::random::Random EnemyRng_;
    Board PlayerBoard_;
    Board EnemyBoard_;
    Hunter PlayerHunter_;
    Hunter EnemyHunter_;
    Size PlayerShots_ = 0;
    Size PlayerHits_ = 0;
    Size EnemyShots_ = 0;
    Size EnemyHits_ = 0;
    Size Turns_ = 0;
    GameStatus Status_ = GameStatus::Playing;
};

char PlayerCellChar(const Board& board, Size index) noexcept {
    switch (board.Cells.Marks[index]) {
        case ShotMark::Miss: return 'o';
        case ShotMark::Hit: return 'X';
        case ShotMark::Sunk: return '#';
        case ShotMark::None: break;
    }
    const Uint8 shipCell = board.Cells.Ships[index];
    if (shipCell == 0u) {
        return '.';
    }
    constexpr char kLetters[kFleetSize] = {'C', 'B', 'R', 'S', 'D'};
    return kLetters[static_cast<Size>(shipCell - 1u)];
}

char EnemyCellChar(const Board& board, Size index) noexcept {
    switch (board.Cells.Marks[index]) {
        case ShotMark::Miss: return 'o';
        case ShotMark::Hit: return 'X';
        case ShotMark::Sunk: return '#';
        case ShotMark::None: return '.';
    }
    return '.';
}

void ShowBoard(const Game& game) noexcept {
    ftl::print("     YOUR FLEET             ENEMY WATERS");
    ftl::print("   0 1 2 3 4 5 6 7 8 9      0 1 2 3 4 5 6 7 8 9");
    for (Size y = 0; y < kBoardSize; ++y) {
        char line[64];
        Size pos = 0;
        line[pos++] = ' ';
        line[pos++] = static_cast<char>('0' + y);
        line[pos++] = ' ';
        for (Size x = 0; x < kBoardSize; ++x) {
            line[pos++] = PlayerCellChar(
                game.PlayerBoard(), Grid::Index(x, y));
            if (x + 1u < kBoardSize) {
                line[pos++] = ' ';
            }
        }
        line[pos++] = ' ';
        line[pos++] = ' ';
        line[pos++] = ' ';
        line[pos++] = ' ';
        line[pos++] = static_cast<char>('0' + y);
        line[pos++] = ' ';
        for (Size x = 0; x < kBoardSize; ++x) {
            line[pos++] = EnemyCellChar(
                game.EnemyBoard(), Grid::Index(x, y));
            if (x + 1u < kBoardSize) {
                line[pos++] = ' ';
            }
        }
        line[pos] = '\0';
        ftl::print(static_cast<const char*>(line));
    }
    ftl::print("Legend: C/B/R/S/D ships, o miss, X hit, # sunk, . unshot");
}

void PrintHelp() noexcept {
    ftl::print("Commands:");
    ftl::print("  show        - draw your fleet and enemy waters");
    ftl::print("  fire x y    - fire at column x row y (0..9)");
    ftl::print("  x y         - shorthand for fire x y");
    ftl::print("  quit        - leave the game");
    ftl::print("  help        - show this help");
}

void PrintRound(const RoundReport& report) noexcept {
    if (report.PlayerShot.Result == ShotResult::Invalid) {
        ftl::print("Invalid shot: coordinate out of range or already fired.");
        return;
    }
    if (report.PlayerShot.Result == ShotResult::Sunk) {
        ftl::print("You fire ->", ResultName(report.PlayerShot.Result),
                   ShipName(report.PlayerShot.ShipIndex));
    } else {
        ftl::print("You fire ->", ResultName(report.PlayerShot.Result));
    }
    if (!report.EnemyActed) {
        return;
    }
    if (report.EnemyShot.Result == ShotResult::Sunk) {
        ftl::print("Enemy fires at", report.EnemyX, report.EnemyY, "->",
                   ResultName(report.EnemyShot.Result),
                   ShipName(report.EnemyShot.ShipIndex));
    } else {
        ftl::print("Enemy fires at", report.EnemyX, report.EnemyY, "->",
                   ResultName(report.EnemyShot.Result));
    }
}

bool EqualsNoCase(const char* left, const char* right) noexcept {
    if (left == nullptr || right == nullptr) {
        return false;
    }
    while (*left != '\0' && *right != '\0') {
        char a = *left++;
        char b = *right++;
        if (a >= 'A' && a <= 'Z') {
            a = static_cast<char>(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = static_cast<char>(b - 'A' + 'a');
        }
        if (a != b) {
            return false;
        }
    }
    return *left == '\0' && *right == '\0';
}

bool IsSpace(char value) noexcept {
    return value == ' ' || value == '\t' || value == '\r' ||
           value == '\n' || value == '\v' || value == '\f';
}

Size Tokenize(char* line, char** tokens, Size capacity) noexcept {
    Size count = 0;
    char* cursor = line;
    while (*cursor != '\0' && count < capacity) {
        while (*cursor != '\0' && IsSpace(*cursor)) {
            ++cursor;
        }
        if (*cursor == '\0') {
            break;
        }
        tokens[count++] = cursor;
        while (*cursor != '\0' && !IsSpace(*cursor)) {
            ++cursor;
        }
        if (*cursor != '\0') {
            *cursor = '\0';
            ++cursor;
        }
    }
    return count;
}

bool ParseCoordinate(const char* text, Size* out) noexcept {
    if (text == nullptr || out == nullptr || *text == '\0') {
        return false;
    }
    Size value = 0;
    for (const char* cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9') {
            return false;
        }
        value = value * 10u + static_cast<Size>(*cursor - '0');
        if (value >= kBoardSize) {
            return false;
        }
    }
    *out = value;
    return true;
}

bool ParseCount(const char* text, Uint64* out) noexcept {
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
    static constexpr Uint64 kSeeds[] = {
        20261220ull, 1337ull, 424242ull};
    ftl::print("Battleship smoke: 3 deterministic autoplay games");
    for (Size i = 0; i < sizeof(kSeeds) / sizeof(kSeeds[0]); ++i) {
        Game game(kSeeds[i]);
        if (!game.IsValid()) {
            ftl::print("FAIL reset invariant seed", kSeeds[i]);
            return 1;
        }
        Size guard = 0;
        while (game.Status() == GameStatus::Playing) {
            if (!game.AutoPlayerTurn() || ++guard > 300u) {
                ftl::print("FAIL autoplay seed", kSeeds[i]);
                return 1;
            }
        }
        if (!game.IsValid()) {
            ftl::print("FAIL final invariant seed", kSeeds[i]);
            return 1;
        }
        ftl::print("seed", kSeeds[i], "result", StatusName(game.Status()),
                   "turns", game.Turns(), "player_shots", game.PlayerShots(),
                   "player_hits", game.PlayerHits(),
                   "enemy_shots", game.EnemyShots(),
                   "enemy_hits", game.EnemyHits());
    }
    ftl::print("smoke ok");
    return 0;
}

int RunBench(Uint64 games) {
    if (games == 0u) {
        ftl::print("bench requires N > 0");
        return 1;
    }
    Game game(0u);
    if (!game.IsValid()) {
        ftl::print("bench init invariant failed");
        return 1;
    }
    Uint64 totalShots = 0;
    Uint64 totalTurns = 0;
    Uint64 totalHits = 0;
    Uint64 playerWins = 0;
    const Uint64 startNs = ftl::time::MonotonicNowNs();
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
    const Uint64 elapsedNs = ftl::time::MonotonicNowNs() - startNs;
    const Uint64 divisorShots = totalShots > 0u ? totalShots : 1u;
    const Uint64 divisorTurns = totalTurns > 0u ? totalTurns : 1u;
    ftl::print("BENCH games", games, "shots", totalShots, "turns",
               totalTurns, "hits", totalHits, "player_wins", playerWins);
    ftl::print("TIME elapsed_ns", elapsedNs, "ns_per_game",
               elapsedNs / games, "ns_per_shot", elapsedNs / divisorShots,
               "ns_per_turn", elapsedNs / divisorTurns);
    return 0;
}

int RunInteractive() {
    const Uint64 seed = ftl::time::MonotonicNowNs();
    Game game(seed);
    if (!game.IsValid()) {
        ftl::print("Failed to initialize game.");
        return 1;
    }
    ftl::print("FTL Battleship: 10x10, fleet 5/4/3/3/2");
    PrintHelp();
    ShowBoard(game);
    char line[192];
    bool running = true;
    while (running) {
        if (game.Status() != GameStatus::Playing) {
            if (game.Status() == GameStatus::PlayerWon) {
                ftl::print("Victory! Enemy fleet destroyed in",
                           game.Turns(), "turns.");
            } else {
                ftl::print("Defeat! Your fleet was destroyed in",
                           game.Turns(), "turns.");
            }
            ftl::print("Stats: player shots", game.PlayerShots(),
                       "hits", game.PlayerHits(), "enemy shots",
                       game.EnemyShots(), "hits", game.EnemyHits());
            ShowBoard(game);
            break;
        }
        (void)ftl::console::Prompt("> ");
        if (!ftl::console::ReadLine(line, sizeof(line))) {
            ftl::print("Input closed.");
            break;
        }
        char* tokens[4] = {};
        const Size tokenCount = Tokenize(line, tokens, 4u);
        if (tokenCount == 0u) {
            continue;
        }
        if (EqualsNoCase(tokens[0], "quit") ||
            EqualsNoCase(tokens[0], "exit")) {
            ftl::print("Goodbye.");
            running = false;
        } else if (EqualsNoCase(tokens[0], "help")) {
            PrintHelp();
        } else if (EqualsNoCase(tokens[0], "show")) {
            ShowBoard(game);
        } else if (EqualsNoCase(tokens[0], "fire") || tokenCount == 2u) {
            const Size coordOffset = EqualsNoCase(tokens[0], "fire") ? 1u : 0u;
            if (tokenCount < coordOffset + 2u) {
                ftl::print("Usage: fire x y (0..9)");
                continue;
            }
            Size x = 0;
            Size y = 0;
            if (!ParseCoordinate(tokens[coordOffset], &x) ||
                !ParseCoordinate(tokens[coordOffset + 1u], &y)) {
                ftl::print("Invalid coordinates: use x y in 0..9.");
                continue;
            }
            const RoundReport report = game.PlayerFire(x, y);
            PrintRound(report);
            ftl::print("Shots: you", game.PlayerShots(), "enemy",
                       game.EnemyShots(), "turn", game.Turns());
        } else {
            ftl::print("Unknown command. Type help.");
        }
    }
    return 0;
}

} // namespace battleship

int main(int argc, char** argv) {
    if (argc >= 2) {
        const char* mode = argv[1];
        if (ftl::cstr::Cmp(mode, "--smoke") == 0) {
            return battleship::RunSmoke();
        }
        if (ftl::cstr::Cmp(mode, "--bench") == 0) {
            if (argc != 3) {
                ftl::print("Usage: battleship --bench N");
                return 2;
            }
            ftl::Uint64 count = 0;
            if (!battleship::ParseCount(argv[2], &count)) {
                ftl::print("Invalid bench count.");
                return 2;
            }
            return battleship::RunBench(count);
        }
        if (ftl::cstr::Cmp(mode, "--help") == 0) {
            ftl::print("Usage: battleship [--smoke | --bench N]");
            return 0;
        }
        ftl::print("Unknown option.");
        return 2;
    }
    return battleship::RunInteractive();
}
