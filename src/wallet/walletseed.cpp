// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "wallet/walletseed.h"

#include "base58.h"
#include "chainparams.h"
#include "crypto/sha256.h"
#include "dstencode.h"
#include "fs.h"
#include "hash.h"
#include "key.h"
#include "pqkey.h"
#include "pubkey.h"
#include "random.h"
#include "script/script.h"
#include "script/standard.h"
#include "sync.h"
#include "util.h"
#include "utilstrencodings.h"
#include "wallet/wallet.h"

#include <openssl/evp.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <vector>

namespace walletseed {

namespace {

const char* const WORDS[] = {
    "abandon", "ability", "able", "about", "above", "absent", "absorb", "abstract",
    "absurd", "abuse", "access", "accident", "account", "accuse", "achieve", "acid",
    "acoustic", "acquire", "across", "act", "action", "actor", "actress", "actual",
    "adapt", "add", "addict", "address", "adjust", "admit", "adult", "advance",
    "advice", "aerobic", "affair", "afford", "afraid", "again", "age", "agent",
    "agree", "ahead", "aim", "air", "airport", "aisle", "alarm", "album",
    "alcohol", "alert", "alien", "all", "alley", "allow", "almost", "alone",
    "alpha", "already", "also", "alter", "always", "amateur", "amazing", "among",
    "amount", "amused", "analyst", "anchor", "ancient", "anger", "angle", "angry",
    "animal", "ankle", "announce", "annual", "another", "answer", "antenna", "antique",
    "anxiety", "any", "apart", "apology", "appear", "apple", "approve", "april",
    "arch", "arctic", "area", "arena", "argue", "arm", "armed", "armor",
    "army", "around", "arrange", "arrest", "arrive", "arrow", "art", "artefact",
    "artist", "artwork", "ask", "aspect", "assault", "asset", "assist", "assume",
    "asthma", "athlete", "atom", "attack", "attend", "attitude", "attract", "auction",
    "audit", "august", "aunt", "author", "auto", "autumn", "average", "avocado",
    "avoid", "awake", "aware", "away", "awesome", "awful", "awkward", "axis",
    "baby", "bachelor", "bacon", "badge", "bag", "balance", "balcony", "ball",
    "bamboo", "banana", "banner", "bar", "barely", "bargain", "barrel", "base",
    "basic", "basket", "battle", "beach", "bean", "beauty", "because", "become",
    "beef", "before", "begin", "behave", "behind", "believe", "below", "belt",
    "bench", "benefit", "best", "betray", "better", "between", "beyond", "bicycle",
    "bid", "bike", "bind", "biology", "bird", "birth", "bitter", "black",
    "blade", "blame", "blanket", "blast", "bleak", "bless", "blind", "blood",
    "blossom", "blouse", "blue", "blur", "blush", "board", "boat", "body",
    "boil", "bomb", "bone", "bonus", "book", "boost", "border", "boring",
    "borrow", "boss", "bottom", "bounce", "box", "boy", "bracket", "brain",
    "brand", "brass", "brave", "bread", "breeze", "brick", "bridge", "brief",
    "bright", "bring", "brisk", "broccoli", "broken", "bronze", "broom", "brother",
    "brown", "brush", "bubble", "buddy", "budget", "buffalo", "build", "bulb",
    "bulk", "bullet", "bundle", "bunker", "burden", "burger", "burst", "bus",
    "business", "busy", "butter", "buyer", "buzz", "cabbage", "cabin", "cable",
    "cactus", "cage", "cake", "call", "calm", "camera", "camp", "can",
    "canal", "cancel", "candy", "cannon", "canoe", "canvas", "canyon", "capable",
    "capital", "captain", "car", "carbon", "card", "cargo", "carpet", "carry",
    "cart", "case", "cash", "casino", "castle", "casual", "cat", "catalog",
    "catch", "category", "cattle", "caught", "cause", "caution", "cave", "ceiling",
    "celery", "cement", "census", "century", "cereal", "certain", "chair", "chalk",
    "champion", "change", "chaos", "chapter", "charge", "chase", "chat", "cheap",
    "check", "cheese", "chef", "cherry", "chest", "chicken", "chief", "child",
    "chimney", "choice", "choose", "chronic", "chuckle", "chunk", "churn", "cigar",
    "cinnamon", "circle", "citizen", "city", "civil", "claim", "clap", "clarify",
    "claw", "clay", "clean", "clerk", "clever", "click", "client", "cliff",
    "climb", "clinic", "clip", "clock", "clog", "close", "cloth", "cloud",
    "clown", "club", "clump", "cluster", "clutch", "coach", "coast", "coconut",
    "code", "coffee", "coil", "coin", "collect", "color", "column", "combine",
    "come", "comfort", "comic", "common", "company", "concert", "conduct", "confirm",
    "congress", "connect", "consider", "control", "convince", "cook", "cool", "copper",
    "copy", "coral", "core", "corn", "correct", "cost", "cotton", "couch",
    "country", "couple", "course", "cousin", "cover", "coyote", "crack", "cradle",
    "craft", "cram", "crane", "crash", "crater", "crawl", "crazy", "cream",
    "credit", "creek", "crew", "cricket", "crime", "crisp", "critic", "crop",
    "cross", "crouch", "crowd", "crucial", "cruel", "cruise", "crumble", "crunch",
    "crush", "cry", "crystal", "cube", "culture", "cup", "cupboard", "curious",
    "current", "curtain", "curve", "cushion", "custom", "cute", "cycle", "dad",
    "damage", "damp", "dance", "danger", "daring", "dash", "daughter", "dawn",
    "day", "deal", "debate", "debris", "decade", "december", "decide", "decline",
    "decorate", "decrease", "deer", "defense", "define", "defy", "degree", "delay",
    "deliver", "demand", "demise", "denial", "dentist", "deny", "depart", "depend",
    "deposit", "depth", "deputy", "derive", "describe", "desert", "design", "desk",
    "despair", "destroy", "detail", "detect", "develop", "device", "devote", "diagram",
    "dial", "diamond", "diary", "dice", "diesel", "diet", "differ", "digital",
    "dignity", "dilemma", "dinner", "dinosaur", "direct", "dirt", "disagree", "discover",
    "disease", "dish", "dismiss", "disorder", "display", "distance", "divert", "divide",
    "divorce", "dizzy", "doctor", "document", "dog", "doll", "dolphin", "domain",
    "donate", "donkey", "donor", "door", "dose", "double", "dove", "draft",
    "dragon", "drama", "drastic", "draw", "dream", "dress", "drift", "drill",
    "drink", "drip", "drive", "drop", "drum", "dry", "duck", "dumb",
    "dune", "during", "dust", "dutch", "duty", "dwarf", "dynamic", "eager",
    "eagle", "early", "earn", "earth", "easily", "east", "easy", "echo",
    "ecology", "economy", "edge", "edit", "educate", "effort", "egg", "eight",
    "either", "elbow", "elder", "electric", "elegant", "element", "elephant", "elevator",
    "elite", "else", "embark", "embody", "embrace", "emerge", "emotion", "employ",
    "empower", "empty", "enable", "enact", "end", "endless", "endorse", "enemy",
    "energy", "enforce", "engage", "engine", "enhance", "enjoy", "enlist", "enough",
    "enrich", "enroll", "ensure", "enter", "entire", "entry", "envelope", "episode",
    "equal", "equip", "era", "erase", "erode", "erosion", "error", "erupt",
    "escape", "essay", "essence", "estate", "eternal", "ethics", "evidence", "evil",
    "evoke", "evolve", "exact", "example", "excess", "exchange", "excite", "exclude",
    "excuse", "execute", "exercise", "exhaust", "exhibit", "exile", "exist", "exit",
    "exotic", "expand", "expect", "expire", "explain", "expose", "express", "extend",
    "extra", "eye", "eyebrow", "fabric", "face", "faculty", "fade", "faint",
    "faith", "fall", "false", "fame", "family", "famous", "fan", "fancy",
    "fantasy", "farm", "fashion", "fat", "fatal", "father", "fatigue", "fault",
    "favorite", "feature", "february", "federal", "fee", "feed", "feel", "female",
    "fence", "festival", "fetch", "fever", "few", "fiber", "fiction", "field",
    "figure", "file", "film", "filter", "final", "find", "fine", "finger",
    "finish", "fire", "firm", "first", "fiscal", "fish", "fit", "fitness",
    "fix", "flag", "flame", "flash", "flat", "flavor", "flee", "flight",
    "flip", "float", "flock", "floor", "flower", "fluid", "flush", "fly",
    "foam", "focus", "fog", "foil", "fold", "follow", "food", "foot",
    "force", "forest", "forget", "fork", "fortune", "forum", "forward", "fossil",
    "foster", "found", "fox", "fragile", "frame", "frequent", "fresh", "friend",
    "fringe", "frog", "front", "frost", "frown", "frozen", "fruit", "fuel",
    "fun", "funny", "furnace", "fury", "future", "gadget", "gain", "galaxy",
    "gallery", "game", "gap", "garage", "garbage", "garden", "garlic", "garment",
    "gas", "gasp", "gate", "gather", "gauge", "gaze", "general", "genius",
    "genre", "gentle", "genuine", "gesture", "ghost", "giant", "gift", "giggle",
    "ginger", "giraffe", "girl", "give", "glad", "glance", "glare", "glass",
    "glide", "glimpse", "globe", "gloom", "glory", "glove", "glow", "glue",
    "goat", "goddess", "gold", "good", "goose", "gorilla", "gospel", "gossip",
    "govern", "gown", "grab", "grace", "grain", "grant", "grape", "grass",
    "gravity", "great", "green", "grid", "grief", "grit", "grocery", "group",
    "grow", "grunt", "guard", "guess", "guide", "guilt", "guitar", "gun",
    "gym", "habit", "hair", "half", "hammer", "hamster", "hand", "happy",
    "harbor", "hard", "harsh", "harvest", "hat", "have", "hawk", "hazard",
    "head", "health", "heart", "heavy", "hedgehog", "height", "hello", "helmet",
    "help", "hen", "hero", "hidden", "high", "hill", "hint", "hip",
    "hire", "history", "hobby", "hockey", "hold", "hole", "holiday", "hollow",
    "home", "honey", "hood", "hope", "horn", "horror", "horse", "hospital",
    "host", "hotel", "hour", "hover", "hub", "huge", "human", "humble",
    "humor", "hundred", "hungry", "hunt", "hurdle", "hurry", "hurt", "husband",
    "hybrid", "ice", "icon", "idea", "identify", "idle", "ignore", "ill",
    "illegal", "illness", "image", "imitate", "immense", "immune", "impact", "impose",
    "improve", "impulse", "inch", "include", "income", "increase", "index", "indicate",
    "indoor", "industry", "infant", "inflict", "inform", "inhale", "inherit", "initial",
    "inject", "injury", "inmate", "inner", "innocent", "input", "inquiry", "insane",
    "insect", "inside", "inspire", "install", "intact", "interest", "into", "invest",
    "invite", "involve", "iron", "island", "isolate", "issue", "item", "ivory",
    "jacket", "jaguar", "jar", "jazz", "jealous", "jeans", "jelly", "jewel",
    "job", "join", "joke", "journey", "joy", "judge", "juice", "jump",
    "jungle", "junior", "junk", "just", "kangaroo", "keen", "keep", "ketchup",
    "key", "kick", "kid", "kidney", "kind", "kingdom", "kiss", "kit",
    "kitchen", "kite", "kitten", "kiwi", "knee", "knife", "knock", "know",
    "lab", "label", "labor", "ladder", "lady", "lake", "lamp", "language",
    "laptop", "large", "later", "latin", "laugh", "laundry", "lava", "law",
    "lawn", "lawsuit", "layer", "lazy", "leader", "leaf", "learn", "leave",
    "lecture", "left", "leg", "legal", "legend", "leisure", "lemon", "lend",
    "length", "lens", "leopard", "lesson", "letter", "level", "liar", "liberty",
    "library", "license", "life", "lift", "light", "like", "limb", "limit",
    "link", "lion", "liquid", "list", "little", "live", "lizard", "load",
    "loan", "lobster", "local", "lock", "logic", "lonely", "long", "loop",
    "lottery", "loud", "lounge", "love", "loyal", "lucky", "luggage", "lumber",
    "lunar", "lunch", "luxury", "lyrics", "machine", "mad", "magic", "magnet",
    "maid", "mail", "main", "major", "make", "mammal", "man", "manage",
    "mandate", "mango", "mansion", "manual", "maple", "marble", "march", "margin",
    "marine", "market", "marriage", "mask", "mass", "master", "match", "material",
    "math", "matrix", "matter", "maximum", "maze", "meadow", "mean", "measure",
    "meat", "mechanic", "medal", "media", "melody", "melt", "member", "memory",
    "mention", "menu", "mercy", "merge", "merit", "merry", "mesh", "message",
    "metal", "method", "middle", "midnight", "milk", "million", "mimic", "mind",
    "minimum", "minor", "minute", "miracle", "mirror", "misery", "miss", "mistake",
    "mix", "mixed", "mixture", "mobile", "model", "modify", "mom", "moment",
    "monitor", "monkey", "monster", "month", "moon", "moral", "more", "morning",
    "mosquito", "mother", "motion", "motor", "mountain", "mouse", "move", "movie",
    "much", "muffin", "mule", "multiply", "muscle", "museum", "mushroom", "music",
    "must", "mutual", "myself", "mystery", "myth", "naive", "name", "napkin",
    "narrow", "nasty", "nation", "nature", "near", "neck", "need", "negative",
    "neglect", "neither", "nephew", "nerve", "nest", "net", "network", "neutral",
    "never", "news", "next", "nice", "night", "noble", "noise", "nominee",
    "noodle", "normal", "north", "nose", "notable", "note", "nothing", "notice",
    "novel", "now", "nuclear", "number", "nurse", "nut", "oak", "obey",
    "object", "oblige", "obscure", "observe", "obtain", "obvious", "occur", "ocean",
    "october", "odor", "off", "offer", "office", "often", "oil", "okay",
    "old", "olive", "olympic", "omit", "once", "one", "onion", "online",
    "only", "open", "opera", "opinion", "oppose", "option", "orange", "orbit",
    "orchard", "order", "ordinary", "organ", "orient", "original", "orphan", "ostrich",
    "other", "outdoor", "outer", "output", "outside", "oval", "oven", "over",
    "own", "owner", "oxygen", "oyster", "ozone", "pact", "paddle", "page",
    "pair", "palace", "palm", "panda", "panel", "panic", "panther", "paper",
    "parade", "parent", "park", "parrot", "party", "pass", "patch", "path",
    "patient", "patrol", "pattern", "pause", "pave", "payment", "peace", "peanut",
    "pear", "peasant", "pelican", "pen", "penalty", "pencil", "people", "pepper",
    "perfect", "permit", "person", "pet", "phone", "photo", "phrase", "physical",
    "piano", "picnic", "picture", "piece", "pig", "pigeon", "pill", "pilot",
    "pink", "pioneer", "pipe", "pistol", "pitch", "pizza", "place", "planet",
    "plastic", "plate", "play", "please", "pledge", "pluck", "plug", "plunge",
    "poem", "poet", "point", "polar", "pole", "police", "pond", "pony",
    "pool", "popular", "portion", "position", "possible", "post", "potato", "pottery",
    "poverty", "powder", "power", "practice", "praise", "predict", "prefer", "prepare",
    "present", "pretty", "prevent", "price", "pride", "primary", "print", "priority",
    "prison", "private", "prize", "problem", "process", "produce", "profit", "program",
    "project", "promote", "proof", "property", "prosper", "protect", "proud", "provide",
    "public", "pudding", "pull", "pulp", "pulse", "pumpkin", "punch", "pupil",
    "puppy", "purchase", "purity", "purpose", "purse", "push", "put", "puzzle",
    "pyramid", "quality", "quantum", "quarter", "question", "quick", "quit", "quiz",
    "quote", "rabbit", "raccoon", "race", "rack", "radar", "radio", "rail",
    "rain", "raise", "rally", "ramp", "ranch", "random", "range", "rapid",
    "rare", "rate", "rather", "raven", "raw", "razor", "ready", "real",
    "reason", "rebel", "rebuild", "recall", "receive", "recipe", "record", "recycle",
    "reduce", "reflect", "reform", "refuse", "region", "regret", "regular", "reject",
    "relax", "release", "relief", "rely", "remain", "remember", "remind", "remove",
    "render", "renew", "rent", "reopen", "repair", "repeat", "replace", "report",
    "require", "rescue", "resemble", "resist", "resource", "response", "result", "retire",
    "retreat", "return", "reunion", "reveal", "review", "reward", "rhythm", "rib",
    "ribbon", "rice", "rich", "ride", "ridge", "rifle", "right", "rigid",
    "ring", "riot", "ripple", "risk", "ritual", "rival", "river", "road",
    "roast", "robot", "robust", "rocket", "romance", "roof", "rookie", "room",
    "rose", "rotate", "rough", "round", "route", "royal", "rubber", "rude",
    "rug", "rule", "run", "runway", "rural", "sad", "saddle", "sadness",
    "safe", "sail", "salad", "salmon", "salon", "salt", "salute", "same",
    "sample", "sand", "satisfy", "satoshi", "sauce", "sausage", "save", "say",
    "scale", "scan", "scare", "scatter", "scene", "scheme", "school", "science",
    "scissors", "scorpion", "scout", "scrap", "screen", "script", "scrub", "sea",
    "search", "season", "seat", "second", "secret", "section", "security", "seed",
    "seek", "segment", "select", "sell", "seminar", "senior", "sense", "sentence",
    "series", "service", "session", "settle", "setup", "seven", "shadow", "shaft",
    "shallow", "share", "shed", "shell", "sheriff", "shield", "shift", "shine",
    "ship", "shiver", "shock", "shoe", "shoot", "shop", "short", "shoulder",
    "shove", "shrimp", "shrug", "shuffle", "shy", "sibling", "sick", "side",
    "siege", "sight", "sign", "silent", "silk", "silly", "silver", "similar",
    "simple", "since", "sing", "siren", "sister", "situate", "six", "size",
    "skate", "sketch", "ski", "skill", "skin", "skirt", "skull", "slab",
    "slam", "sleep", "slender", "slice", "slide", "slight", "slim", "slogan",
    "slot", "slow", "slush", "small", "smart", "smile", "smoke", "smooth",
    "snack", "snake", "snap", "sniff", "snow", "soap", "soccer", "social",
    "sock", "soda", "soft", "solar", "soldier", "solid", "solution", "solve",
    "someone", "song", "soon", "sorry", "sort", "soul", "sound", "soup",
    "source", "south", "space", "spare", "spatial", "spawn", "speak", "special",
    "speed", "spell", "spend", "sphere", "spice", "spider", "spike", "spin",
    "spirit", "split", "spoil", "sponsor", "spoon", "sport", "spot", "spray",
    "spread", "spring", "spy", "square", "squeeze", "squirrel", "stable", "stadium",
    "staff", "stage", "stairs", "stamp", "stand", "start", "state", "stay",
    "steak", "steel", "stem", "step", "stereo", "stick", "still", "sting",
    "stock", "stomach", "stone", "stool", "story", "stove", "strategy", "street",
    "strike", "strong", "struggle", "student", "stuff", "stumble", "style", "subject",
    "submit", "subway", "success", "such", "sudden", "suffer", "sugar", "suggest",
    "suit", "summer", "sun", "sunny", "sunset", "super", "supply", "supreme",
    "sure", "surface", "surge", "surprise", "surround", "survey", "suspect", "sustain",
    "swallow", "swamp", "swap", "swarm", "swear", "sweet", "swift", "swim",
    "swing", "switch", "sword", "symbol", "symptom", "syrup", "system", "table",
    "tackle", "tag", "tail", "talent", "talk", "tank", "tape", "target",
    "task", "taste", "tattoo", "taxi", "teach", "team", "tell", "ten",
    "tenant", "tennis", "tent", "term", "test", "text", "thank", "that",
    "theme", "then", "theory", "there", "they", "thing", "this", "thought",
    "three", "thrive", "throw", "thumb", "thunder", "ticket", "tide", "tiger",
    "tilt", "timber", "time", "tiny", "tip", "tired", "tissue", "title",
    "toast", "tobacco", "today", "toddler", "toe", "together", "toilet", "token",
    "tomato", "tomorrow", "tone", "tongue", "tonight", "tool", "tooth", "top",
    "topic", "topple", "torch", "tornado", "tortoise", "toss", "total", "tourist",
    "toward", "tower", "town", "toy", "track", "trade", "traffic", "tragic",
    "train", "transfer", "trap", "trash", "travel", "tray", "treat", "tree",
    "trend", "trial", "tribe", "trick", "trigger", "trim", "trip", "trophy",
    "trouble", "truck", "true", "truly", "trumpet", "trust", "truth", "try",
    "tube", "tuition", "tumble", "tuna", "tunnel", "turkey", "turn", "turtle",
    "twelve", "twenty", "twice", "twin", "twist", "two", "type", "typical",
    "ugly", "umbrella", "unable", "unaware", "uncle", "uncover", "under", "undo",
    "unfair", "unfold", "unhappy", "uniform", "unique", "unit", "universe", "unknown",
    "unlock", "until", "unusual", "unveil", "update", "upgrade", "uphold", "upon",
    "upper", "upset", "urban", "urge", "usage", "use", "used", "useful",
    "useless", "usual", "utility", "vacant", "vacuum", "vague", "valid", "valley",
    "valve", "van", "vanish", "vapor", "various", "vast", "vault", "vehicle",
    "velvet", "vendor", "venture", "venue", "verb", "verify", "version", "very",
    "vessel", "veteran", "viable", "vibrant", "vicious", "victory", "video", "view",
    "village", "vintage", "violin", "virtual", "virus", "visa", "visit", "visual",
    "vital", "vivid", "vocal", "voice", "void", "volcano", "volume", "vote",
    "voyage", "wage", "wagon", "wait", "walk", "wall", "walnut", "want",
    "warfare", "warm", "warrior", "wash", "wasp", "waste", "water", "wave",
    "way", "wealth", "weapon", "wear", "weasel", "weather", "web", "wedding",
    "weekend", "weird", "welcome", "west", "wet", "whale", "what", "wheat",
    "wheel", "when", "where", "whip", "whisper", "wide", "width", "wife",
    "wild", "will", "win", "window", "wine", "wing", "wink", "winner",
    "winter", "wire", "wisdom", "wise", "wish", "witness", "wolf", "woman",
    "wonder", "wood", "wool", "word", "work", "world", "worry", "worth",
    "wrap", "wreck", "wrestle", "wrist", "write", "wrong", "yard", "year",
    "yellow", "you", "young", "youth", "zebra", "zero", "zone", "zoo",
};

const size_t WORDS_COUNT = 2048;

std::string TrimWhitespace(const std::string& input)
{
    size_t begin = 0;
    size_t end = input.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(input[begin])))
        ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1])))
        --end;
    return input.substr(begin, end - begin);
}

bool FindWord(const std::string& word, size_t& indexOut)
{
    size_t lo = 0;
    size_t hi = WORDS_COUNT;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int cmp = word.compare(WORDS[mid]);
        if (cmp == 0) {
            indexOut = mid;
            return true;
        }
        if (cmp < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return false;
}

bool SplitAndNormalize(const std::string& input, std::vector<std::string>& wordsOut,
                       std::string& normalizedOut, std::string& error)
{
    wordsOut.clear();
    std::string current;
    for (size_t i = 0; i < input.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(input[i]);
        if (std::isspace(c)) {
            if (!current.empty()) {
                wordsOut.push_back(current);
                current.clear();
            }
            continue;
        }
        if (c < 0x21 || c > 0x7e) {
            error = "Recovery phrase contains invalid characters";
            return false;
        }
        current.push_back(static_cast<char>(std::tolower(c)));
    }
    if (!current.empty())
        wordsOut.push_back(current);
    if (wordsOut.empty()) {
        error = "Recovery phrase is empty";
        return false;
    }
    normalizedOut.clear();
    for (size_t i = 0; i < wordsOut.size(); ++i) {
        if (i)
            normalizedOut += ' ';
        normalizedOut += wordsOut[i];
    }
    return true;
}

bool ValidateMnemonicInternal(const std::string& mnemonic, std::string& normalizedOut,
                              std::vector<unsigned char>& entropyOut, std::string& error)
{
    std::vector<std::string> words;
    if (!SplitAndNormalize(mnemonic, words, normalizedOut, error))
        return false;
    if (words.size() != 12 && words.size() != 24) {
        error = "Recovery phrase must contain 12 or 24 words";
        return false;
    }

    std::vector<int> bits;
    bits.reserve(words.size() * 11);
    for (size_t i = 0; i < words.size(); ++i) {
        size_t index = 0;
        if (!FindWord(words[i], index)) {
            error = "Recovery phrase contains an unknown word: " + words[i];
            return false;
        }
        for (int bit = 10; bit >= 0; --bit)
            bits.push_back((index >> bit) & 1);
    }

    const size_t totalBits = bits.size();
    const size_t entropyBits = totalBits * 32 / 33;
    const size_t checksumBits = totalBits - entropyBits;
    std::vector<unsigned char> entropy(entropyBits / 8, 0);
    for (size_t i = 0; i < entropyBits; ++i) {
        if (bits[i])
            entropy[i / 8] |= static_cast<unsigned char>(1 << (7 - (i % 8)));
    }

    unsigned char hash[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(entropy.data(), entropy.size()).Finalize(hash);
    for (size_t i = 0; i < checksumBits; ++i) {
        const int expected = (hash[i / 8] >> (7 - (i % 8))) & 1;
        if (bits[entropyBits + i] != expected) {
            error = "Recovery phrase checksum is invalid";
            return false;
        }
    }
    entropyOut = entropy;
    return true;
}

bool MakeMasterKey(const std::vector<unsigned char>& seedBytes, CKey& keyOut)
{
    if (seedBytes.size() < 32)
        return false;
    for (unsigned int nonce = 0; nonce < 1000; ++nonce) {
        unsigned char material[32];
        if (nonce == 0) {
            memcpy(material, seedBytes.data(), 32);
        } else {
            CSHA256 hasher;
            hasher.Write(seedBytes.data(), seedBytes.size());
            unsigned char counter[4] = {
                static_cast<unsigned char>((nonce >> 24) & 0xff),
                static_cast<unsigned char>((nonce >> 16) & 0xff),
                static_cast<unsigned char>((nonce >> 8) & 0xff),
                static_cast<unsigned char>(nonce & 0xff)
            };
            hasher.Write(counter, sizeof(counter));
            hasher.Finalize(material);
        }
        CKey candidate;
        candidate.Set(material, material + 32, true);
        if (candidate.IsValid()) {
            keyOut = candidate;
            return true;
        }
    }
    return false;
}

bool TryDecodeRawMasterKey(const std::string& input, CKey& keyOut)
{
    if (input.empty() || input.find_first_of(" \t\r\n") != std::string::npos)
        return false;

    // WIF-encoded wallet master private key.
    CBitcoinSecret secret;
    if (secret.SetString(input)) {
        CKey key = secret.GetKey();
        if (key.IsValid()) {
            keyOut = key;
            return true;
        }
    }

    // 64-character hexadecimal private key.
    if (input.size() == 64) {
        std::vector<unsigned char> bytes(32, 0);
        for (size_t i = 0; i < 32; ++i) {
            int hi = HexDigit(input[i * 2]);
            int lo = HexDigit(input[i * 2 + 1]);
            if (hi < 0 || lo < 0)
                return false;
            bytes[i] = static_cast<unsigned char>((hi << 4) | lo);
        }
        CKey key;
        key.Set(bytes.begin(), bytes.end(), true);
        if (key.IsValid()) {
            keyOut = key;
            return true;
        }
    }
    return false;
}

} // namespace

bool GenerateMnemonic(int wordCount, std::string& mnemonicOut, std::string& error)
{
    if (wordCount != 12 && wordCount != 24) {
        error = "Word count must be 12 or 24";
        return false;
    }
    const size_t totalBits = static_cast<size_t>(wordCount) * 11;
    const size_t entropyBits = totalBits * 32 / 33;
    const size_t entropyBytes = entropyBits / 8;
    const size_t checksumBits = entropyBits / 32;

    std::vector<unsigned char> entropy(entropyBytes);
    GetStrongRandBytes(entropy.data(), static_cast<int>(entropy.size()));

    unsigned char hash[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(entropy.data(), entropy.size()).Finalize(hash);

    std::vector<int> bits;
    bits.reserve(totalBits);
    for (size_t i = 0; i < entropy.size(); ++i) {
        for (int bit = 7; bit >= 0; --bit)
            bits.push_back((entropy[i] >> bit) & 1);
    }
    for (size_t i = 0; i < checksumBits; ++i)
        bits.push_back((hash[i / 8] >> (7 - (i % 8))) & 1);

    mnemonicOut.clear();
    for (int w = 0; w < wordCount; ++w) {
        size_t index = 0;
        for (int j = 0; j < 11; ++j)
            index = (index << 1) | bits[w * 11 + j];
        if (w)
            mnemonicOut += ' ';
        mnemonicOut += WORDS[index];
    }
    return true;
}

bool ValidateMnemonic(const std::string& mnemonic, std::string& normalizedOut, std::string& error)
{
    std::vector<unsigned char> entropy;
    return ValidateMnemonicInternal(mnemonic, normalizedOut, entropy, error);
}

bool DeriveSeed(const std::string& mnemonic, const std::string& passphrase,
                std::vector<unsigned char>& seedOut, std::string& error)
{
    std::string normalized;
    std::vector<unsigned char> entropy;
    if (!ValidateMnemonicInternal(mnemonic, normalized, entropy, error))
        return false;
    const std::string salt = "mnemonic" + passphrase;
    seedOut.assign(64, 0);
    if (PKCS5_PBKDF2_HMAC(normalized.c_str(), static_cast<int>(normalized.size()),
                          reinterpret_cast<const unsigned char*>(salt.data()),
                          static_cast<int>(salt.size()), 2048, EVP_sha512(),
                          static_cast<int>(seedOut.size()), seedOut.data()) != 1) {
        seedOut.clear();
        error = "Unable to derive recovery seed";
        return false;
    }
    return true;
}

bool DeriveMasterKey(const std::string& recoveryInput, CKey& keyOut,
                     bool& restoredFromMasterKey, std::string& error)
{
    restoredFromMasterKey = false;
    const std::string trimmed = TrimWhitespace(recoveryInput);
    if (trimmed.empty()) {
        error = "Enter a recovery phrase or HD master key";
        return false;
    }
    if (TryDecodeRawMasterKey(trimmed, keyOut)) {
        restoredFromMasterKey = true;
        return true;
    }

    std::string normalized;
    std::vector<unsigned char> entropy;
    if (!ValidateMnemonicInternal(recoveryInput, normalized, entropy, error)) {
        error += "; enter a 12/24-word BIP39 English phrase or the wallet master key (WIF or 64 hex characters)";
        return false;
    }
    std::vector<unsigned char> seed;
    if (!DeriveSeed(normalized, "", seed, error))
        return false;
    if (!MakeMasterKey(seed, keyOut)) {
        error = "Unable to derive wallet master key";
        return false;
    }
    return true;
}

bool ValidateWalletFileName(const std::string& input, std::string& normalizedOut, std::string& error)
{
    std::string name = TrimWhitespace(input);
    if (name.empty()) {
        error = "Enter a wallet file name";
        return false;
    }
    if (name == "." || name == ".." || name.size() > 64) {
        error = "Invalid wallet file name";
        return false;
    }
    for (size_t i = 0; i < name.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(name[i]);
        if (!std::isalnum(c) && c != '.' && c != '_' && c != '-') {
            error = "Wallet name may only contain letters, digits, '.', '_' and '-'";
            return false;
        }
    }
    if (fs::path(name).extension().empty())
        name += ".dat";
    fs::path path(name);
    if (path.has_parent_path() || path.filename().string() != name) {
        error = "Wallet file must stay inside the data directory";
        return false;
    }
    normalizedOut = name;
    return true;
}

bool CreateWallet(const std::string& walletFileIn,
                  const std::string& recoveryInput,
                  int nRequired,
                  int nKeys,
                  bool createQAddress,
                  std::string& primaryAddress,
                  std::string& qAddress,
                  std::string& redeemScriptHex,
                  bool& restoredFromMasterKey,
                  std::string& error)
{
    primaryAddress.clear();
    qAddress.clear();
    redeemScriptHex.clear();
    restoredFromMasterKey = false;

    std::string walletFile;
    if (!ValidateWalletFileName(walletFileIn, walletFile, error))
        return false;
    if (fs::exists(GetDataDir() / walletFile)) {
        error = "Wallet file already exists: " + walletFile;
        return false;
    }
    const bool multisig = nKeys > 0;
    if (multisig) {
        if (nKeys < 2 || nKeys > 7) {
            error = "Multisig wallets must use between 2 and 7 keys";
            return false;
        }
        if (nRequired < 1 || nRequired > nKeys) {
            error = "Required signatures must be between 1 and the total number of keys";
            return false;
        }
    } else if (nRequired != 0) {
        error = "Required signatures set without a multisig key count";
        return false;
    }
    if (createQAddress && !MLDSA44Available()) {
        error = "ML-DSA-44 is unavailable; cannot create a Q address";
        return false;
    }

    CKey masterKey;
    if (!DeriveMasterKey(recoveryInput, masterKey, restoredFromMasterKey, error))
        return false;

    CWallet wallet(walletFile);
    bool fFirstRun = false;
    if (wallet.LoadWallet(fFirstRun) != DB_LOAD_OK) {
        error = "Unable to create wallet database";
        return false;
    }
    if (!fFirstRun) {
        error = "Wallet file already contains an initialized wallet";
        return false;
    }
    if (!wallet.InitializeHDMasterKey(masterKey)) {
        error = "Unable to store the HD master key";
        return false;
    }

    if (!multisig) {
        CPubKey key;
        {
            LOCK(wallet.cs_wallet);
            key = wallet.GenerateNewKey();
        }
        if (!key.IsValid()) {
            error = "Unable to generate primary wallet key";
            return false;
        }
        if (!wallet.SetDefaultKey(key)) {
            error = "Unable to store default key";
            return false;
        }
        if (!wallet.SetAddressBook(key.GetID(), "Primary receiving address", "receive")) {
            error = "Unable to store primary address in wallet";
            return false;
        }
        primaryAddress = EncodeDestination(key.GetID());
    } else {
        std::vector<CPubKey> keys;
        keys.reserve(nKeys);
        for (int i = 0; i < nKeys; ++i) {
            CPubKey key;
            {
                LOCK(wallet.cs_wallet);
                key = wallet.GenerateNewKey();
            }
            if (!key.IsValid()) {
                error = "Unable to generate multisig key";
                return false;
            }
            keys.push_back(key);
        }
        CScript redeemScript = GetScriptForMultisig(nRequired, keys);
        if (redeemScript.size() > MAX_SCRIPT_ELEMENT_SIZE) {
            error = "Multisig redeem script is too large";
            return false;
        }
        if (!wallet.AddCScript(redeemScript)) {
            error = "Unable to store multisig redeem script";
            return false;
        }
        CScriptID scriptID(redeemScript);
        if (!wallet.SetDefaultKey(keys[0])) {
            error = "Unable to store default multisig key";
            return false;
        }
        const std::string label = strprintf("%d-of-%d multisig", nRequired, nKeys);
        if (!wallet.SetAddressBook(scriptID, label, "receive")) {
            error = "Unable to store multisig address in wallet";
            return false;
        }
        primaryAddress = EncodeDestination(scriptID);
        redeemScriptHex = HexStr(redeemScript);
    }

    if (createQAddress) {
        CPQKeyID pqKeyID;
        if (!wallet.GenerateNewPQKey(pqKeyID)) {
            error = "Unable to generate Q address";
            return false;
        }
        if (!wallet.SetAddressBook(pqKeyID, "Quantum Q", "receive")) {
            error = "Unable to store Q address in wallet";
            return false;
        }
        qAddress = EncodeDestination(pqKeyID);
    }

    return true;
}

} // namespace walletseed
