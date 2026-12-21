#include "ftl.hpp"

namespace battleship {


inline constexpr size_t kBoardSize = 10;
inline constexpr size_t kCellCount = kBoardSize * kBoardSize;
inline constexpr size_t kFleetSize = 5;
inline constexpr size_t kMaxShipLength = 5;
inline constexpr size_t kTotalShipCells = 17;

inline constexpr const char* kShipNames[kFleetSize] = {
    "Carrier", "Battleship", "Cruiser", "Submarine", "Destroyer"};
inline constexpr size_t kShipLengths[kFleetSize] = {5, 4, 3, 3, 2};

enum class ShotResult : uint8_t { Invalid = 0, Miss = 1, Hit = 2, Sunk = 3 };
enum class ShotMark : uint8_t { None = 0, Miss = 1, Hit = 2, Sunk = 3 };
enum class GameStatus : uint8_t { Playing = 0, PlayerWon = 1, EnemyWon = 2 };

struct ShotOutcome {
    ShotResult Result = ShotResult::Invalid;
    size_t ShipIndex = kFleetSize;
};

struct RoundReport {
    ShotOutcome PlayerShot;
    bool EnemyActed = false;
    size_t EnemyX = 0;
    size_t EnemyY = 0;
    ShotOutcome EnemyShot;
};

const char* ShipName(size_t index) noexcept {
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
    uint8_t Ships[kCellCount] = {};
    ShotMark Marks[kCellCount] = {};

    static constexpr size_t Index(size_t x, size_t y) noexcept {
        return y * kBoardSize + x;
    }

    static constexpr bool InBounds(size_t x, size_t y) noexcept {
        return x < kBoardSize && y < kBoardSize;
    }

    void Clear() noexcept {
        for (size_t i = 0; i < kCellCount; ++i) {
            Ships[i] = 0u;
            Marks[i] = ShotMark::None;
        }
    }

    bool IsValid() const noexcept {
        for (size_t i = 0; i < kCellCount; ++i) {
            if (Ships[i] > kFleetSize) {
                return false;
            }
            const uint8_t mark = static_cast<uint8_t>(Marks[i]);
            if (mark > static_cast<uint8_t>(ShotMark::Sunk)) {
                return false;
            }
        }
        return true;
    }
};

struct Ship {
    size_t Length = 0;
    size_t Hits = 0;
    size_t Cells[kMaxShipLength] = {};

    bool Sunk() const noexcept {
        return Length > 0u && Hits >= Length;
    }

    bool IsValid() const noexcept {
        if (Length == 0u || Length > kMaxShipLength || Hits > Length) {
            return false;
        }
        for (size_t i = 0; i < Length; ++i) {
            if (Cells[i] >= kCellCount) {
                return false;
            }
            for (size_t j = i + 1u; j < Length; ++j) {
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
        for (size_t i = 0; i < kFleetSize; ++i) {
            Ship ship;
            ship.Length = kShipLengths[i];
            if (!Ships_.push_back(ship)) {
                return false;
            }
        }
        return Ships_.size() == kFleetSize;
    }

    size_t Count() const noexcept {
        return Ships_.size();
    }

    Ship& operator[](size_t index) noexcept {
        return Ships_[index];
    }

    const Ship& operator[](size_t index) const noexcept {
        return Ships_[index];
    }

    bool AllSunk() const noexcept {
        if (Ships_.size() != kFleetSize) {
            return false;
        }
        for (size_t i = 0; i < kFleetSize; ++i) {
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
        for (size_t i = 0; i < kFleetSize; ++i) {
            if (Ships_[i].Length != kShipLengths[i] || !Ships_[i].IsValid()) {
                return false;
            }
            for (size_t j = i + 1u; j < kFleetSize; ++j) {
                for (size_t a = 0; a < Ships_[i].Length; ++a) {
                    for (size_t b = 0; b < Ships_[j].Length; ++b) {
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

    bool CanPlace(size_t length, size_t x, size_t y, bool horizontal) const noexcept {
        for (size_t c = 0; c < length; ++c) {
            const size_t cx = x + (horizontal ? c : 0u);
            const size_t cy = y + (horizontal ? 0u : c);
            if (!Grid::InBounds(cx, cy)) {
                return false;
            }
            if (Cells.Ships[Grid::Index(cx, cy)] != 0u) {
                return false;
            }
        }
        return true;
    }

    void CommitShip(size_t shipIndex, size_t x, size_t y, bool horizontal) noexcept {
        Ship& ship = Ships[shipIndex];
        for (size_t c = 0; c < ship.Length; ++c) {
            const size_t cx = x + (horizontal ? c : 0u);
            const size_t cy = y + (horizontal ? 0u : c);
            const size_t index = Grid::Index(cx, cy);
            Cells.Ships[index] = static_cast<uint8_t>(shipIndex + 1u);
            ship.Cells[c] = index;
        }
    }

    bool PlaceFleet(ftl::rng::Random& rng) noexcept {
        for (size_t shipIndex = 0; shipIndex < Ships.Count(); ++shipIndex) {
            const size_t length = Ships[shipIndex].Length;
            bool placed = false;
            for (size_t attempt = 0; attempt < 256u && !placed; ++attempt) {
                const bool horizontal = (rng.NextU32() & 1u) != 0u;
                const size_t maxX = horizontal ? kBoardSize - length : kBoardSize;
                const size_t maxY = horizontal ? kBoardSize : kBoardSize - length;
                const size_t x = static_cast<size_t>(rng.RangeU32(
                    0u, static_cast<uint32_t>(maxX - 1u)));
                const size_t y = static_cast<size_t>(rng.RangeU32(
                    0u, static_cast<uint32_t>(maxY - 1u)));
                if (CanPlace(length, x, y, horizontal)) {
                    CommitShip(shipIndex, x, y, horizontal);
                    placed = true;
                }
            }
            if (!placed) {
                for (size_t orientation = 0; orientation < 2u && !placed; ++orientation) {
                    const bool horizontal = orientation == 0u;
                    const size_t maxX = horizontal ? kBoardSize - length : kBoardSize;
                    const size_t maxY = horizontal ? kBoardSize : kBoardSize - length;
                    for (size_t y = 0; y < maxY && !placed; ++y) {
                        for (size_t x = 0; x < maxX && !placed; ++x) {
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

    bool Reset(ftl::rng::Random& rng) noexcept {
        Cells.Clear();
        if (!Ships.Reset()) {
            return false;
        }
        return PlaceFleet(rng);
    }

    ShotOutcome Fire(size_t x, size_t y) noexcept {
        ShotOutcome outcome;
        if (!Grid::InBounds(x, y)) {
            return outcome;
        }
        const size_t index = Grid::Index(x, y);
        if (Cells.Marks[index] != ShotMark::None) {
            return outcome;
        }
        const uint8_t shipCell = Cells.Ships[index];
        if (shipCell == 0u) {
            Cells.Marks[index] = ShotMark::Miss;
            outcome.Result = ShotResult::Miss;
            return outcome;
        }
        const size_t shipIndex = static_cast<size_t>(shipCell - 1u);
        Ship& ship = Ships[shipIndex];
        ++ship.Hits;
        outcome.ShipIndex = shipIndex;
        if (ship.Sunk()) {
            outcome.Result = ShotResult::Sunk;
            for (size_t c = 0; c < ship.Length; ++c) {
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
        size_t occupied = 0;
        size_t expected = 0;
        for (size_t s = 0; s < kFleetSize; ++s) {
            const Ship& ship = Ships[s];
            expected += ship.Length;
            for (size_t c = 0; c < ship.Length; ++c) {
                if (Cells.Ships[ship.Cells[c]] !=
                    static_cast<uint8_t>(s + 1u)) {
                    return false;
                }
            }
        }
        for (size_t i = 0; i < kCellCount; ++i) {
            if (Cells.Ships[i] != 0u) {
                ++occupied;
                const size_t shipIndex =
                    static_cast<size_t>(Cells.Ships[i] - 1u);
                if (shipIndex >= kFleetSize) {
                    return false;
                }
                const Ship& ship = Ships[shipIndex];
                bool found = false;
                for (size_t c = 0; c < ship.Length; ++c) {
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
    size_t Queue[kCellCount] = {};
    uint8_t Queued[kCellCount] = {};
    size_t Head = 0;
    size_t Tail = 0;

    void Clear() noexcept {
        Head = 0;
        Tail = 0;
        for (size_t i = 0; i < kCellCount; ++i) {
            Queued[i] = 0u;
        }
    }

    bool Enqueue(size_t index) noexcept {
        if (index >= kCellCount || Queued[index] != 0u || Tail >= kCellCount) {
            return false;
        }
        Queued[index] = 1u;
        Queue[Tail++] = index;
        return true;
    }

    bool Pop(size_t* out) noexcept {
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

size_t ChooseRandomUnshot(const Grid& grid, ftl::rng::Random& rng) noexcept {
    for (size_t attempt = 0; attempt < kCellCount; ++attempt) {
        const size_t index = static_cast<size_t>(
            rng.BoundedU32(static_cast<uint32_t>(kCellCount)));
        if (grid.Marks[index] == ShotMark::None) {
            return index;
        }
    }
    for (size_t i = 0; i < kCellCount; ++i) {
        if (grid.Marks[i] == ShotMark::None) {
            return i;
        }
    }
    return kCellCount;
}

size_t ChooseTarget(Hunter& hunter, const Grid& grid,
                  ftl::rng::Random& rng) noexcept {
    size_t index = kCellCount;
    while (hunter.Pop(&index)) {
        if (index < kCellCount && grid.Marks[index] == ShotMark::None) {
            return index;
        }
    }
    return ChooseRandomUnshot(grid, rng);
}

void TryEnqueueNeighbor(Hunter& hunter, const Grid& grid,
                        size_t index) noexcept {
    if (index < kCellCount && grid.Marks[index] == ShotMark::None) {
        (void)hunter.Enqueue(index);
    }
}

void EnqueueNeighbors(Hunter& hunter, const Grid& grid,
                      size_t index) noexcept {
    const size_t x = index % kBoardSize;
    const size_t y = index / kBoardSize;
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

void UpdateHunter(Hunter& hunter, const Grid& grid, size_t index,
                  ShotOutcome outcome) noexcept {
    if (outcome.Result == ShotResult::Hit) {
        EnqueueNeighbors(hunter, grid, index);
    } else if (outcome.Result == ShotResult::Sunk) {
        hunter.Clear();
    }
}

class Game {
public:
    explicit Game(uint64_t seed) noexcept {
        (void)Reset(seed);
    }

    bool Reset(uint64_t seed) noexcept {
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

    RoundReport PlayerFire(size_t x, size_t y) noexcept {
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
        const size_t index = ChooseTarget(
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
        if (static_cast<uint8_t>(Status_) > static_cast<uint8_t>(GameStatus::EnemyWon)) {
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
    size_t PlayerShots() const noexcept { return PlayerShots_; }
    size_t PlayerHits() const noexcept { return PlayerHits_; }
    size_t EnemyShots() const noexcept { return EnemyShots_; }
    size_t EnemyHits() const noexcept { return EnemyHits_; }
    size_t Turns() const noexcept { return Turns_; }

private:
    void EnemyTurn(RoundReport& report) noexcept {
        if (Status_ != GameStatus::Playing) {
            return;
        }
        const size_t index = ChooseTarget(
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

    ftl::rng::Random PlacementRng_;
    ftl::rng::Random PlayerRng_;
    ftl::rng::Random EnemyRng_;
    Board PlayerBoard_;
    Board EnemyBoard_;
    Hunter PlayerHunter_;
    Hunter EnemyHunter_;
    size_t PlayerShots_ = 0;
    size_t PlayerHits_ = 0;
    size_t EnemyShots_ = 0;
    size_t EnemyHits_ = 0;
    size_t Turns_ = 0;
    GameStatus Status_ = GameStatus::Playing;
};

char PlayerCellChar(const Board& board, size_t index) noexcept {
    switch (board.Cells.Marks[index]) {
        case ShotMark::Miss: return 'o';
        case ShotMark::Hit: return 'X';
        case ShotMark::Sunk: return '#';
        case ShotMark::None: break;
    }
    const uint8_t shipCell = board.Cells.Ships[index];
    if (shipCell == 0u) {
        return '.';
    }
    constexpr char kLetters[kFleetSize] = {'C', 'B', 'R', 'S', 'D'};
    return kLetters[static_cast<size_t>(shipCell - 1u)];
}

char EnemyCellChar(const Board& board, size_t index) noexcept {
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
    for (size_t y = 0; y < kBoardSize; ++y) {
        char line[64];
        size_t pos = 0;
        line[pos++] = ' ';
        line[pos++] = static_cast<char>('0' + y);
        line[pos++] = ' ';
        for (size_t x = 0; x < kBoardSize; ++x) {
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
        for (size_t x = 0; x < kBoardSize; ++x) {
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

size_t Tokenize(char* line, char** tokens, size_t capacity) noexcept {
    size_t count = 0;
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

bool ParseCoordinate(const char* text, size_t* out) noexcept {
    if (text == nullptr || out == nullptr || *text == '\0') {
        return false;
    }
    size_t value = 0;
    for (const char* cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9') {
            return false;
        }
        value = value * 10u + static_cast<size_t>(*cursor - '0');
        if (value >= kBoardSize) {
            return false;
        }
    }
    *out = value;
    return true;
}

bool ParseCount(const char* text, uint64_t* out) noexcept {
    if (text == nullptr || out == nullptr || *text == '\0') {
        return false;
    }
    uint64_t value = 0;
    const uint64_t maximum = ~static_cast<uint64_t>(0u);
    for (const char* cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9') {
            return false;
        }
        const uint64_t digit = static_cast<uint64_t>(*cursor - '0');
        if (value > (maximum - digit) / 10u) {
            return false;
        }
        value = value * 10u + digit;
    }
    *out = value;
    return true;
}

int RunSmoke() {
    static constexpr uint64_t kSeeds[] = {
        20261220ull, 1337ull, 424242ull};
    ftl::print("Battleship smoke: 3 deterministic autoplay games");
    for (size_t i = 0; i < sizeof(kSeeds) / sizeof(kSeeds[0]); ++i) {
        Game game(kSeeds[i]);
        if (!game.IsValid()) {
            ftl::print("FAIL reset invariant seed", kSeeds[i]);
            return 1;
        }
        size_t guard = 0;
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

int RunBench(uint64_t games) {
    if (games == 0u) {
        ftl::print("bench requires N > 0");
        return 1;
    }
    Game game(0u);
    if (!game.IsValid()) {
        ftl::print("bench init invariant failed");
        return 1;
    }
    uint64_t totalShots = 0;
    uint64_t totalTurns = 0;
    uint64_t totalHits = 0;
    uint64_t playerWins = 0;
    const uint64_t startNs = ftl::time::MonotonicNowNs();
    for (uint64_t g = 0; g < games; ++g) {
        const uint64_t seed = 0xb4771e5a1ull ^ (g * 0x9e3779b97f4a7c15ull);
        if (!game.Reset(seed)) {
            return 1;
        }
        size_t guard = 0;
        while (game.Status() == GameStatus::Playing) {
            if (!game.AutoPlayerTurn() || ++guard > 300u) {
                return 1;
            }
        }
        totalShots += static_cast<uint64_t>(game.PlayerShots() +
                                          game.EnemyShots());
        totalTurns += static_cast<uint64_t>(game.Turns());
        totalHits += static_cast<uint64_t>(game.PlayerHits() +
                                         game.EnemyHits());
        if (game.Status() == GameStatus::PlayerWon) {
            ++playerWins;
        }
    }
    const uint64_t elapsedNs = ftl::time::MonotonicNowNs() - startNs;
    const uint64_t divisorShots = totalShots > 0u ? totalShots : 1u;
    const uint64_t divisorTurns = totalTurns > 0u ? totalTurns : 1u;
    ftl::print("BENCH games", games, "shots", totalShots, "turns",
               totalTurns, "hits", totalHits, "player_wins", playerWins);
    ftl::print("TIME elapsed_ns", elapsedNs, "ns_per_game",
               elapsedNs / games, "ns_per_shot", elapsedNs / divisorShots,
               "ns_per_turn", elapsedNs / divisorTurns);
    return 0;
}

int RunInteractive() {
    const uint64_t seed = ftl::time::MonotonicNowNs();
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
        const size_t tokenCount = Tokenize(line, tokens, 4u);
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
            const size_t coordOffset = EqualsNoCase(tokens[0], "fire") ? 1u : 0u;
            if (tokenCount < coordOffset + 2u) {
                ftl::print("Usage: fire x y (0..9)");
                continue;
            }
            size_t x = 0;
            size_t y = 0;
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
            uint64_t count = 0;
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
