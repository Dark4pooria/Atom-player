// Tests of the subtitle files that belong to a film, part of player_tests.cpp.
#include "engine/subtitle_finder.h"
#include "engine/subtitle_gate.h"
#include "engine/subtitle_queue.h"

namespace {

void write(const fs::path& path, const std::string& content = "1\n00:00:00,000 --> 00:00:30,000\nHello\n") { std::ofstream(path, std::ios::binary) << content; }

fs::path emptyFolder(const wchar_t* name) {
    const fs::path path = folder() / name;
    fs::remove_all(L"\\\\?\\" + path.native());       // also what is too deep for plain paths
    fs::create_directories(path);
    return path;
}

// What is found for a film, one after the other.
std::wstring found(const fs::path& film) {
    std::wstring names;
    for (const FoundSubtitle& file : findSubtitles(film, L"en-GB")) names += fs::relative(file.path, film.parent_path()).wstring() + L"|";
    return names;
}

std::string cues(int count, const char* times, const char* text = "x") {
    std::string all;
    for (int i = 0; i < count; ++i) (all += times) += text;
    return all;
}

SubtitleCheck check(const std::string& content) {
    const fs::path path = folder() / "gate.srt";
    write(path, content);
    return checkSubtitle(path);
}

std::vector<std::wstring> externalSubtitles(const PlayerState& state, bool onlySelected = false) {
    std::vector<std::wstring> labels;
    for (const Track& t : state.tracks) if (t.type == TrackType::Subtitle && t.external && (t.selected || !onlySelected)) labels.push_back(t.label);
    return labels;
}

}  // namespace

TEST(subtitles_are_found_by_name) {
    const fs::path in = emptyFolder(L"found");
    for (const wchar_t* sub : {L"Subs", L"Subtitles"}) fs::create_directories(in / sub);
    for (const wchar_t* name : {L"film.mkv", L"film 2.mkv", L"film.srt", L"FILM.10.srt", L"film.9.srt", L"film.en.srt", L"film (English).forced.ass", L"film 2.srt", L"film 2.de.srt", L"film2.srt", L"film3.srt", L"films.srt",
                                L"other.srt", L"film.txt", L"film.jpg", L"film.srt.bak", L"film.idx", L"film.sub", L"film.de.sub", L"Subs/film.fr.srt", L"Subs/English.srt", L"Subs/film 2.fr.srt", L"Subtitles/film.vtt"}) write(in / name);
    fs::create_directories(in / "film.folder.srt");
    const std::wstring names = found(in / "film.mkv");
    std::printf("  %s\n", toUtf8(names).c_str());
    CHECK_EQ(names, L"film (English).forced.ass|film.9.srt|FILM.10.srt|film.de.sub|film.en.srt|film.idx|film.srt|Subs\\film.fr.srt|Subtitles\\film.vtt|");
    CHECK_EQ(found(in / "film 2.mkv"), L"film 2.de.srt|film 2.srt|Subs\\film 2.fr.srt|");
    CHECK_EQ(found(in / "missing.mkv"), L"");
    CHECK_EQ(found(in / "nowhere" / "film.mkv"), L"");

    const fs::path deep = in / std::wstring(120, L'a') / std::wstring(120, L'b');      // longer than old programs can take
    fs::create_directories(longPath(deep));
    write(longPath(deep / "film.srt"));
    CHECK_EQ(findSubtitles(longPath(deep / "film.mkv"), L"en-GB").size(), size_t{1});
    fs::remove_all(L"\\\\?\\" + in.native());
}

// Windows follows such a link, even to another PC. Needs the right to create links, which accounts without "developer mode" lack.
TEST(links_are_not_followed) {
    const fs::path in = fs::temp_directory_path() / "atom-player-links", outside = fs::temp_directory_path() / "atom-player-outside";
    for (const fs::path& path : {in, outside, outside / "deeper"}) fs::create_directories(path);
    for (const wchar_t* name : {L"film.srt", L"film.sub", L"film.mkv", L"deeper/episode.mkv"}) write(outside / name);
    write(in / "film.mkv");
    write(in / "film.de.srt");
    write(in / "film.idx");
    const auto link = [&](const wchar_t* name, const fs::path& target, DWORD kind) {
        return CreateSymbolicLinkW((in / name).c_str(), target.c_str(), kind | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != 0;
    };
    const bool made = link(L"film.srt", outside / "film.srt", 0) && link(L"film.sub", outside / "film.sub", 0) && link(L"Subs", outside, SYMBOLIC_LINK_FLAG_DIRECTORY) &&
                      link(L"Season 2", outside / "deeper", SYMBOLIC_LINK_FLAG_DIRECTORY) && link(L"film 2.mkv", outside / "film.mkv", 0);
    if (made) {
        CHECK(isSymbolicLink(in / "film.srt") && isSymbolicLink(in / "Subs"));
        CHECK_EQ(found(in / "film.mkv"), L"film.de.srt|");
        CHECK(expandPaths({in}).media == std::vector<std::wstring>{in / "film.mkv"});
        CHECK_EQ(expandPaths({in / "Season 2"}).media.size(), size_t{1});       // named by the user
    }
    CHECK(!isSymbolicLink(in / "film.mkv") && !isSymbolicLink(in) && !isSymbolicLink(in / "missing"));
    for (const fs::path& path : {in, outside}) fs::remove_all(path);
    if (!made) std::printf("  symbolic links need developer mode here\n");
    if (!made) throw atom::test::Skip{};
}

TEST(the_right_subtitle_comes_first) {
    const std::wstring_view order[] = {L".en", L".eng.sdh", L"", L".cc", L".English.forced", L".forced", L".fr", L".fr.hi", L".fr.forced"};
    for (size_t i = 1; i < std::size(order); ++i) CHECK(subtitleRank(order[i - 1], L"en-GB") < subtitleRank(order[i], L"en-GB"));
    for (const wchar_t* german : {L".de", L".ger", L".deu", L"_GERMAN", L" (Deutsch)", L".de-AT", L"-de"}) CHECK_EQ(subtitleRank(german, L"de-DE"), 0);
    CHECK_EQ(subtitleRank(L".en.hi", L"en-US"), 1);         // for the hard of hearing
    CHECK_EQ(subtitleRank(L".hi", L"hi-IN"), 0);            // Hindi
    CHECK(subtitleRank(L".de", L"en-GB") > subtitleRank(L"", L"en-GB"));
}

TEST(the_subtitle_gate) {
    const auto fine = SubtitleCheck::Fine, large = SubtitleCheck::TooLarge;
    const char *moment = "1\n00:00:01,000 --> 00:00:02,000\n", *backwards = "1\n00:00:02,000 --> 00:00:01,000\n", *frames = "{10}{20}", *seconds = "[1][2]", *subViewer = "00:00:01.00,00:00:02.00\n",
               *ass = "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,", *old = "Dialogue: Marked=0,0:00:01.00,0:00:02.00,Default,,0,0,0,,", *web = "00:01.000 --> 00:02.000 line:0\n";
    for (const char* times : {moment, backwards, frames, seconds, subViewer, ass, old, web}) {
        CHECK(check(cues(5'000, times, "x\n\n")) == fine);
        CHECK(check(cues(5'001, times, "x\n\n")) == large);
        CHECK(check(cues(5'001, times, "x\r\r")) == large);
    }
    // Other ways to write times that the engine understands too. All of these were seen on screen at the same moment.
    const std::string script = "Dialogue: " + std::string(80, '0') + ",0:00:01.00,0:00:30.00,Default,,0,0,0,,", apart = "0:00:01.00" + std::string(90, ' ') + "0:00:30.00 D ";
    for (const std::string& times : {std::string("0:00:01.00 0:00:30.00 D "), std::string("@100 @3000 D "), apart, script, std::string("\t00:00:01,000 --> 00:00:30,000\n"), std::string(90, ' ') + "00:00:01,000 --> 00:00:30,000\n",
                                     std::string("+00:00:01,000 --> 00:00:30,000\n"), std::string("00: 00: 01, 000 --> 00: 00: 30, 000\n"), std::string("00:00:01,000000000 --> 00:00:30,000\n"), std::string("{ +24}{ 720}"),
                                     std::string("+24, +720,"), std::string("-29 29\n"), std::string("<time begin=\"0:00:01\" end=\"0:00:30\"/>"), std::string("text<TIME begin=1>")}) {
        CHECK(check(cues(5'000, times.c_str(), "x\n\n")) == fine);
        CHECK(check(cues(5'001, times.c_str(), "x\n\n")) == large);
    }
    std::string hidden;                                     // each begins at another time, but all are there at 0:00:30
    for (int i = 0; i < 5'001; ++i) hidden += std::format("-{}:00:01,000 --> 00:00:30,000\nx\n\n", i);
    CHECK(check(hidden) == large);
    CHECK(check(cues(5'001, "<time begin=\"0:00:01\" end=\"0:00:30\"/>")) == large);               // in one line
    std::string film;                                       // one after the other: any number of them
    for (int i = 0; i < 100'000; ++i) film += std::format("{}\n{:02}:{:02}:{:02},000 --> {:02}:{:02}:{:02},900\nLine\n\n", i, i / 3600, i / 60 % 60, i % 60, i / 3600, i / 60 % 60, i % 60);
    CHECK(check(film) == fine);

    // JACOsub, AQTitle and MPSub, as programs write them: a long film with one cue after the other.
    const auto cue = [](int i, const char* unit) { return std::format("{}:{:02}:{:02}.{} {}:{:02}:{:02}.{} D Line\n", i / 3600, i / 60 % 60, i % 60, unit, i / 3600, i / 60 % 60, i % 60, "20"); };
    std::string jacosub, marks, waits = "FORMAT=TIME\n\n", units = "#T 25\n";
    for (int i = 0; i < 20'000; ++i) {
        jacosub += cue(i, "05");
        marks += std::format("-->> {}\nLine\n-->> {}\n\n", i * 50, i * 50 + 40);
        waits += std::format("{} 2.5\nLine\n\n", i % 3 * 0.5);
        units += std::format("@{} @{} D Line\n", i * 50, i * 50 + 40);
    }
    for (const std::string& real : {jacosub, "#TIMERES 100\n" + jacosub, "#TITLE film\n#TIMERES 100\n" + jacosub, "#TIMERES 100\n#Title\n" + jacosub, "#T\n" + jacosub, "#t100\n" + jacosub, "#D 1\n" + units, marks, waits}) CHECK(check(real) == fine);
    CHECK(check("#TeamAtom\n" + film + "#Tomorrow\n") == fine);       // no JACOsub
    // Hostile ones. Units behind the point may add minutes, the size of a unit may stand anywhere, and huge ones start at 0 again.
    std::string late;
    for (int i = 0; i < 5'001; ++i) late += std::format("0:00:01.{} 0:00:01.900000 D x\n", i);
    CHECK(check(late) == large);
    for (const char* unit : {"#T 1\n", "#TIMERES 0\n", "#t -1\n", "#TIMERES 2147483648\n", "#T 9999999\n"}) CHECK(check(unit + jacosub) == (std::string_view(unit) == "#T 1\n" ? fine : large));
    CHECK(check(jacosub + "#T 1\n") == large);
    CHECK(check(cues(2'501, "-->> 0\nx\n-->> 100000\n\n")) == large);
    CHECK(check(cues(5'001, "-->> 0\nx\n-->>+100000\n\n")) == large);
    std::string cut;                                        // each begins at another time, and what tells the long end lies behind the first 80 characters
    for (int i = 0; i < 5'001; ++i) cut += std::format("{:02}:{:02}:{:02},000 -->{}09:00:00,000\nx\n\n", i / 3600, i / 60 % 60, i % 60, std::string(62, ' '));
    CHECK(check(cut) == large);
    for (const char* text : {"1\n", "- 3 men and 4 women\n", "{\\an8}text\n", "[music] 1 2\n", "<i>1 2</i>\n", "0:00:01:text\n", "[00:01.00]text\n"}) CHECK(check(cues(20'000, text)) == fine);

    // The engine ends a line at a zero too. In UTF-16 that is a whole zero, or half a pair, but not the zero half of a letter.
    const std::string zero(1, '\0');
    const auto joined = [](const std::string& times, const std::string& end) {
        std::string all;
        for (int i = 0; i < 5'001; ++i) all.append(times).append(i % 1'000 ? end : "\n");
        return all;
    };
    for (const std::string& times : {std::string(ass) + "x", std::string("{10}{20}x"), std::string("0:00:01.0 0:00:30.0 D x")}) CHECK(check(joined(times, zero)) == large);
    std::string minutes;                                    // a second has 30 units, or only one: 90,000 of them are 50 minutes or a day
    for (int i = 0; i < 8'000; ++i) minutes += std::format("{}:{:02}:{:02}.0 {}:{:02}:{:02}.90000 D x\n", i / 3600, i / 60 % 60, i % 60, i / 3600, i / 60 % 60, i % 60);
    CHECK(check(minutes) == fine);
    CHECK(check("#x" + zero + "#T 1\n" + minutes) == large);
    const auto utf16 = [](std::u16string_view text, bool highFirst = false) {
        std::string bytes;
        for (const char16_t c : text) {
            const char low = static_cast<char>(c & 0xFF), high = static_cast<char>(c >> 8);
            (bytes += highFirst ? high : low) += highFirst ? low : high;
        }
        return bytes;
    };
    const auto letters = [](const std::string& text) { return std::u16string(text.begin(), text.end()); };
    for (const bool highFirst : {false, true}) {
        const std::string mark = highFirst ? "\xFE\xFF" : "\xFF\xFE";
        CHECK(check(mark + utf16(letters(cues(5'000, moment, "x\n\n")), highFirst)) == fine);
        CHECK(check(mark + utf16(letters(cues(5'001, moment, "x\n\n")), highFirst)) == large);
        CHECK(check(mark + utf16(letters(joined(std::string(ass) + "x", zero)), highFirst)) == large);
        std::u16string broken, foreign;                     // half a pair ends the line; letters like U+0D0A do not
        for (int i = 0; i < 5'001; ++i) {
            broken += letters(ass) + u"x" + (i % 1'000 ? std::u16string{0xD800, u'x'} : u"\n");
            foreign += u"Dialogue: \u0D0A" + letters(ass + 10) + u"x\n";
        }
        CHECK(check(mark + utf16(broken, highFirst)) == large);
        CHECK(check(mark + utf16(foreign, highFirst)) == large);
        CHECK(check(mark + utf16(letters(film), highFirst)) == fine);
    }

    // The engine cuts the lines of SRT files after 4,095 letters and reads the rest as lines of their own.
    CHECK(check(cues(5'001, (std::string(4'095, 'z') + "00:00:01,000 --> 00:00:30,000\n").c_str(), "x\n\n")) == large);
    CHECK(check(cues(2'501, (std::string(4'078, ' ') + "0:0:1,0-->0:0:9,00:0:1,0-->0:0:9,0\n").c_str(), "x\n\n")) == large);
    const std::string drawing = cues(1'000, "m 100 200 l 300 400 ");      // as effects have them, with numbers wherever a line would be cut
    std::string drawings = "[Script Info]\n\n[Events]\n";
    for (int i = 0; i < 1'500; ++i) drawings += std::format("Dialogue: 0,0:{:02}:{:02}.00,0:{:02}:{:02}.90,Default,,0,0,0,,{{\\p1}}{}\n", i / 60, i % 60, i / 60, i % 60, drawing);
    CHECK(check(drawings) == fine);

    // What stands behind the seconds: hundredths in Spruce STL, a decimal fraction in SubViewer.
    std::string hundredths, fractions, captions = "Scenarist_SCC V1.0\n\n", sbv;
    for (int i = 0; i < 20'000; ++i) {
        hundredths += std::format("0:0:0:{} , 0:0:1:0 , x\n", 60 + i % 40);
        fractions += std::format("0:0:1.9{:02},0:0:2.00\nx\n\n", i % 100);
        captions += std::format("{:02}:{:02}:{:02}{}00\t9420 9420 94ae 94ae\n\n", i / 3600, i / 60 % 60, i % 60, i % 2 ? ';' : ':');
        sbv += std::format("{}:{:02}:{:02}.050,{}:{:02}:{:02}.999\nx\n\n", i / 3600, i / 60 % 60, i % 60, i / 3600, i / 60 % 60, i % 60);
    }
    CHECK(check("$FontName=Arial\n" + hundredths) == large);
    CHECK(check(fractions) == large);
    CHECK(check(sbv) == fine);
    CHECK(check(captions) == fine);                         // for television: each takes the place of those that began before it
    for (const char* times : {"00:00:01:00\t9420 9420\n", "00:00:01;00\t9420 9420\n", "00:00:01:00\tT52S524F67\n"}) {
        const std::string name = times[12] == 'T' ? "File Format=MacCaption_MCC V1.0\n\n" : "Scenarist_SCC V1.0\n\n";
        CHECK(check(name + cues(5'000, times, "")) == fine);
        CHECK(check(name + cues(5'001, times, "")) == large);
    }
    for (const char* times : {"+0:00:01:00\tadea\n", "0:0:0001::0\tadea\n", "00:00:01:00:adea\n", "00:00:01:00xadea\n", "00:00:01:00.5\tadea\n"}) CHECK(check("Scenarist_SCC V1.0\n\n" + cues(5'001, times, "")) == large);
    const std::string captionInLongLine = "00:00:01:00\tadea" + std::string(4'095 - 16, ' ');            // the engine cuts them into 5,002 lines
    CHECK(check("Scenarist_SCC V1.0\n\n" + cues(82, (cues(61, captionInLongLine.c_str(), "") + "\n").c_str(), "")) == large);
    CHECK(check(cues(5'001, "\xEF\xBB\xBF{10}{20}", "x\n")) == large);     // a mark at the start of every line
    std::string longCues;                                   // the engine knows the unit of time only at the very start of a line
    for (int i = 0; i < 8'000; ++i) longCues += std::format("{}:{:02}:{:02}.00 {}:{:02}:{:02}.199999 D x\n", i / 3600, i / 60 % 60, i % 60, i / 3600, i / 60 % 60, i % 60);
    CHECK(check("#T 200000\n" + longCues) == fine);
    for (const std::string& start : {std::string("\xEF\xBB\xBF"), std::string("#C x\n "), std::string("#C x\n") + std::string(600, '\t')}) CHECK(check(start + "#T 200000\n" + longCues) == large);
    for (const char* time : {"[0:1.0]", "[0:1e0]", "[+0:1]", "[0:0x1]"}) {      // lyrics: a copy of the text for every time
        CHECK(check("[00:01.00]a\n[00:02.00]b\n" + cues(3'000, time, "") + std::string(60'000, 'z') + "\n") == large);
        CHECK(check("[00:01.00]a\n[00:02.00]b\n" + cues(3'000, time, "") + "z\n") == fine);
        for (const char* text : {"[", "[zz][zz]", "[a:b]"}) CHECK(check("[00:01.00]a\n[00:02.00]b\n" + cues(3'000, time, "") + text + std::string(60'000, 'z') + "\n") == large);
    }
    std::string spruce;                                     // no captions, whatever a line says
    for (int i = 0; i < 5'001; ++i) spruce += std::format("{}:{:02}:{:02}:0 , +9:0:0:0 , x\n", i / 3600, i / 60 % 60, i % 60);
    for (const char* start : {"", "$FontName=Arial\n", "$FontName=Arial\nScenarist_SCC V1.0\n", "Scenarist_SCC V1.0\n"}) CHECK(check(start + spruce) == large);

    // Times that no program writes, but the engine reads. All of these were at the same moment on screen, or could be.
    std::string point, comma, twice, late1, turned, captioned, lettered;
    for (int i = 0; i < 5'001; ++i) {
        const std::string at = std::format("{}:{:02}:{:02}", i / 3600, i / 60 % 60, i % 60);
        point += std::format("Dialogue: 0,{}.00,{}x9999999,Default,,0,0,0,,x\n", at, at);              // any sign will do for the point
        comma += std::format("Dialogue: 0,{}.00,{},9999999,Default,,0,0,0,,x\n", at, at);
        twice += std::format("Dialogue: 0,{}.00,{}\r9999999,Default,,0,0,0,,x\n", at, at);
        late1 += std::format("Dialogue: 0,3314:{:02}:{:02}.00,3314:{:02}:{:02}.50,Default,,0,0,0,,x\n", i / 60 % 60, i % 60, i / 60 % 60, i % 60);      // too long for the engine's numbers
        turned += std::format("Dialogue: 0,{}.90,{}.00,Default,,0,0,0,,x\n", at, at);                   // ends before it begins
        captioned += std::format("0:0:{}:{}\t9420 942f\n", 330'000 - 33 * i, 1000 * i);                // every one at the same moment
        lettered += std::format("0:0:{}:{}\tfc20 942f\n", 330'000 - 33 * i, 1000 * i);
    }
    for (std::string* caption : {&captioned, &lettered}) caption->insert(0, "Scenarist_SCC V1.0\n\n");
    CHECK(check(turned) == fine);                           // the engine leaves them out
    for (const std::string& odd : {point, comma, twice, late1, captioned, lettered}) CHECK(check(odd) == large);
    std::string waiting = "FORMAT=TIME\n29 29\nx\n\n" + cues(5'001, "-29 29\n", "x\n\n");
    for (const char* mark : {"\xFF\xFE\n", "\xFE\xFF\n", "\xFF\xFE\n\n"}) CHECK(check(mark + waiting) == large);      // a false mark: MPSub is read byte by byte

    CHECK(check(moment + std::string(256 * 1024, 'x') + "\n") == fine);
    CHECK(check(moment + std::string(256 * 1024 + 1, 'x')) == large);
    CHECK(check(cues(1'500'000, "", "x\n")) == fine);
    CHECK(check(cues(1'500'001, "", "x\n")) == large);
    CHECK(check(cues(1'400'000, "", std::string(80, 'M').append("\n").c_str())) == large);       // 113 MB

    const std::string pictures("PG\0\1\2\3\0\0\0\0\x16\0\x13", 13), matroska("\x1A\x45\xDF\xA3\xA3\x42\x82\x88matroska\x18\x53\x80\x67\1\0\0", 23), noise(1'000'000, '\1');
    CHECK(check(pictures + noise) == fine);                 // pictures have no lines
    CHECK(check(matroska + noise) == fine);
    for (const std::string front : {"PG", "PG\n", "PG12345678\x16\t\t", "\x1A\x45\xDF\xA3", "\x1A\x45\xDF\xA3\nFORMAT=TIME\n", "\x1A\x45\xDF\xA3******** START SCRIPT ********\n"}) {
        CHECK(check(front + noise) == large);
        CHECK(check(front + noise + std::string(10, '\0')) == large);
    }
    for (const char* odd : {"", "\n", "{", "{1}{", "Dialogue:", "Dialogue: 0,", "1:", "1:2 -->", " --> ", "99999999999999999999999999999999999999999999999999:1 --> 1"}) CHECK(check(odd) == fine);

    // Lyrics: the engine keeps a copy of the text for every time in front of it.
    std::string lyrics, song;
    for (int line = 0; line < 5; ++line) {
        for (int i = 0; i < 5'000; ++i) lyrics += std::format("[{:02}:{:02}.{:02}]", line, i / 100, i % 100);
        lyrics += std::string(100'000, 'x') + "\n";
    }
    for (int i = 0; i < 200; ++i) song += std::format("[{:02}:{:02}.00] [{:02}:{:02}.00]La la la\n", i / 60, i % 60, i / 60 + 4, i % 60);
    CHECK(check(lyrics) == large);
    CHECK(check(lyrics.substr(0, 150'001)) == large);       // one line of them
    CHECK(check(song) == fine);
    CHECK(check(cues(1'400, "", (cues(1'100, "[00:01.00]", "") + "x\n").c_str())) == large);      // 1.5 million cues

    // Files that are loaded together share the limits.
    SubtitleText used;
    write(folder() / "gate.srt", cues(700'000, "", "x\n"));
    for (const auto expected : {fine, fine, large, large}) CHECK(checkSubtitle(folder() / "gate.srt", used) == expected);
    CHECK_EQ(used.lines, size_t{1'400'000});                // what was refused takes nothing
    CHECK_EQ(used.bytes, uint64_t{2'800'002});
    write(folder() / "gate.srt");
    CHECK(checkSubtitle(folder() / "gate.srt", used) == fine);
    CHECK(checkSubtitle(folder() / "no such file.srt") == SubtitleCheck::Unreadable);
    CHECK(checkSubtitle(folder()) == SubtitleCheck::Unreadable);
    fs::remove(folder() / "gate.srt");
}

// Hardly anybody has such files, and the gate does not count their cues. The engine knows them by what is in them.
TEST(formats_without_a_gate_are_refused) {
    const fs::path in = emptyFolder(L"refused");
    fs::copy_file(film(), in / "film.mp4");
    write(in / "ted.srt", R"({"captions":[{"duration":29000,"content":"One","startOfParagraph":true,"startTime":0},{"duration":29000,"content":"Two","startOfParagraph":false,"startTime":0}]})");
    write(in / "subviewer 1.srt", "[DELAY]\n0\n******** START SCRIPT ********\n[00:00:00]\nHello\n[00:00:30]\n\n");
    write(in / "good.srt");
    Stage s;
    REQUIRE(s.open(in / "film.mp4"));
    for (const wchar_t* name : {L"ted.srt", L"subviewer 1.srt", L"good.srt"}) s.player().addSubtitle(in / name);
    CHECK(s.wait([&] { return externalSubtitles(s.state(), true) == std::vector<std::wstring>{L"good.srt"}; }, 3000));
    CHECK(externalSubtitles(s.state()) == std::vector<std::wstring>{L"good.srt"});
    s.shutDown();
    fs::remove_all(in);
}

// What the user chooses counts in the same budget as what was found beside the film: the engine keeps them all.
TEST(chosen_subtitles_share_the_budget_of_the_film) {
    const fs::path in = emptyFolder(L"budget");
    write(in / "film.mkv", "");
    const std::string half = cues(800'000, "", "x\n");         // fine alone, too many lines together
    write(in / "film.srt", half);
    write(in / "chosen.srt", half);
    SubtitleQueue queue([] {});
    const auto next = [&queue] {
        std::optional<SubtitleQueue::File> file;
        for (int i = 0; i < 3000 && !(file = queue.next()); ++i) Sleep(10);
        return file;
    };
    queue.reset();
    queue.find((in / "film.mkv").wstring());
    const std::optional<SubtitleQueue::File> found = next();
    REQUIRE(found);
    CHECK(found->path == (in / "film.srt").wstring() && found->check == SubtitleCheck::Fine);
    queue.choose((in / "chosen.srt").wstring());
    std::optional<SubtitleQueue::File> chosen = next();
    REQUIRE(chosen);
    CHECK(chosen->chosen && chosen->check == SubtitleCheck::TooLarge);
    queue.choose((in / "film.srt").wstring());                  // the engine has that one already and keeps one copy
    chosen = next();
    REQUIRE(chosen);
    CHECK(chosen->check == SubtitleCheck::Fine);
    queue.reset();                                              // the next film has a budget of its own
    queue.choose((in / "chosen.srt").wstring());
    chosen = next();
    REQUIRE(chosen);
    CHECK(chosen->check == SubtitleCheck::Fine);
    fs::remove_all(in);
}

// Every one of these is allowed, but the engine keeps about 900 MB for each.
TEST(many_large_subtitles_beside_the_film) {
    const fs::path in = emptyFolder(L"many");
    fs::copy_file(film(), in / "film.mp4");
    std::string lines;
    for (int i = 0; i < 1'400'000; ++i) lines += std::format("{{{}}}{{{}}}x\n", i, i + 1);
    for (int i = 0; i < 6; ++i) write(in / std::format("film.{}.sub", i), lines);
    write(in / "film.en.srt");                              // the best one for an English Windows, and small
    std::string lyrics;
    for (int line = 0; line < 5; ++line) {
        for (int i = 0; i < 5'000; ++i) lyrics += std::format("[{:02}:{:02}.{:02}]", line, i / 100, i % 100);
        lyrics += std::string(100'000, 'x') + "\n";
    }
    write(in / "film.lrc", lyrics);

    const auto memory = [] {
        PROCESS_MEMORY_COUNTERS_EX counters{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof counters);
        return counters.PrivateUsage / 1e6;
    };
    Stage s;
    const double before = memory();
    REQUIRE(s.open(in / "film.mp4"));
    CHECK(s.wait([&] { return externalSubtitles(s.state()).size() >= 2; }, 20'000));
    s.run(1'000);
    std::printf("  %zu of 8 files are listed, %.0f MB more than before\n", externalSubtitles(s.state()).size(), memory() - before);
    CHECK_EQ(externalSubtitles(s.state()).size(), size_t{2});
    CHECK(memory() - before < 1'500);
    CHECK(s.state().position > 1);
    s.shutDown();
    fs::remove_all(in);
}

TEST(subtitles_beside_the_film) {
    const fs::path in = emptyFolder(L"beside"), elsewhere = emptyFolder(L"elsewhere");
    fs::copy_file(shortFilm(), in / "a.mp4");
    fs::copy_file(film(), in / "b.mp4");
    fs::copy_file(film(), in / "c.mp4");
    const std::string nonsense = cues(20'000, "1\n00:00:00,000 --> 00:00:30,000\n", "x\n\n");
    for (const wchar_t* name : {L"b.10.srt", L"b.9.srt", L"b.srt", L"c.srt"}) write(in / name);
    write(in / "b.8.srt", nonsense);
    write(elsewhere / "large.srt", nonsense);
    write(elsewhere / "broken.srt", "no subtitles at all");
    write(elsewhere / "good.srt");

    Stage s;
    const auto listed = [&](size_t count) { return s.wait([&] { return externalSubtitles(s.state()).size() >= count; }, 3000); };
    const auto shown = [&](const wchar_t* name) { return s.wait([&] { return externalSubtitles(s.state(), true) == std::vector<std::wstring>{name}; }, 3000); };
    REQUIRE(s.wait([&] { return s.state().ready; }));
    s.player().load(in / "c.mp4");                          // left at once: its subtitle must not turn up at the next film
    REQUIRE(s.open(in / "b.mp4"));
    CHECK(listed(3));
    CHECK(shown(L"b.srt"));                                 // in the middle of the list, so not just the first or the last
    s.run(200);
    const std::vector<std::wstring> inOrder = {L"b.9.srt", L"b.10.srt", L"b.srt"};      // and nothing about b.8.srt
    CHECK(externalSubtitles(s.state()) == inOrder);

    // The user's own choice, with a message when it cannot be.
    s.player().setPaused(true);
    s.player().selectTrack(TrackType::Subtitle, 0);
    REQUIRE(s.wait([&] { return s.state().paused && externalSubtitles(s.state(), true).empty(); }, 3000));
    s.run(200);
    CHECK_EQ(s.count(PlayerEvent::Message), 0);             // nothing about b.8.srt, which nobody chose
    const std::vector<uint32_t> plain = s.capture().pixels;
    for (const auto& [bad, why] : {std::pair(L"large.srt", L"This subtitle file is too large to be shown"), {L"broken.srt", L"This subtitle file cannot be read"},
                                   {L"missing.srt", L"This subtitle file cannot be read"}, {L"http://127.0.0.1/a.srt", L"Only files on this PC or in shared folders can be opened"}}) {
        s.clear();
        s.player().addSubtitle(std::wstring_view(bad).starts_with(L"http") ? std::wstring(bad) : (elsewhere / bad).wstring());
        REQUIRE(s.waitFor(PlayerEvent::Message, 2000));
        CHECK_EQ(s.last(PlayerEvent::Message)->text, why);
    }
    s.run(200);
    CHECK(s.capture().pixels == plain);                     // no text of the engine
    CHECK(externalSubtitles(s.state()) == inOrder);
    for (const fs::path& path : {elsewhere / "good.srt", in / "b.9.srt"}) s.player().addSubtitle(path);
    CHECK(shown(L"b.9.srt"));                               // the last one chosen, and it is not in the list twice
    CHECK_EQ(externalSubtitles(s.state()).size(), size_t{4});

    // Switched off for one film, they stay off for the next one.
    s.player().selectTrack(TrackType::Subtitle, 0);
    REQUIRE(s.open(in / "c.mp4"));
    CHECK(listed(1));
    s.run(200);
    CHECK(externalSubtitles(s.state(), true).empty());

    // Chosen before the ones beside the film were there.
    s.player().load(in / "b.mp4");
    s.player().addSubtitle(elsewhere / "good.srt");
    CHECK(listed(4));
    CHECK(shown(L"good.srt"));
    REQUIRE(s.open(in / "a.mp4"));
    CHECK(externalSubtitles(s.state()).empty());
    s.shutDown();
    for (const fs::path& path : {in, elsewhere}) fs::remove_all(path);
}
