// The friends button (top right while the menu is open) and the panel it opens beside the menu: the friends list, the
// player's own page, and the pages behind them (docs/friends-lobby.md, "The panel"). In the menu's RmlUi context, a
// document of its own over the menu's; with a highlight of its own, so only one of the two shows one at a time.
//
// It only looks at net::FriendsClient and asks it: nothing here waits for the lobby.
#pragma once

#include "net/friends.hpp"
#include "ui/faces.hpp"
#include "ui/name_letters.hpp"

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Rml {
class Context;
class Element;
class ElementDocument;
} // namespace Rml

namespace ui {

// What the window does for the panel.
struct FriendsHost {
    std::function<void(const std::string&)> say;                      // a notice at the bottom, a few seconds
    std::function<std::string()> player_name;                         // for a new account ("" if the player never chose one)
    std::function<std::string(const std::string& code)> save_code;    // the recovery code in a file: its name ("" if it can't)
    std::function<void(const std::string& url)> open_page;            // a page in the player's browser
    std::function<void()> to_front;                                   // the game's window, back from it
    bool discord = false;                                             // (login with Discord can be offered here)
    std::function<int()> chinese_way;                                 // how Chinese is typed on a controller (ui::ChineseWay; -1: never chosen),
    std::function<void(int)> chose_chinese_way;                       // the last one used kept
    std::function<int()> chinese_simplified;                          // and which letters: 1 simplified, 0 traditional (-1: never chosen)
    std::function<void(bool)> chose_chinese_simplified;
    Faces faces{};                                                    // the players' pictures (none: a question mark for all)
};

// "Last seen 2 days ago", from the seconds since.
std::string last_seen_text(int64_t seconds);

class SwitchMotion;

class FriendsPanel {
public:
    using Clock = std::chrono::steady_clock;

    FriendsPanel(net::FriendsClient& client, FriendsHost host);
    ~FriendsPanel();

    bool init(Rml::Context* context, SDL_Window* window, const std::set<std::string>& flags);
    void menu_opened();
    void menu_closed();

    bool open() const { return open_; }
    bool focused() const { return open_ && focus_; } // (it has the highlight and the keys, not the menu)
    void unfocus();
    void change_name(); // (opened on the account's name and picture: Network play's Player name)
    float room() const; // (how far from the window's right edge the button's left end is, in dp)
    bool wants_text() const;  // (SDL's text input: a name or, on a touch screen, a code being typed)
    bool wants_code() const;  // (and it is a code: no corrections)

    // An event while the menu is open; true if it was the panel's. page_types: the menu's page takes letters itself;
    // right_free: Right does nothing on the menu's row (then it goes to the open panel).
    bool event(const SDL_Event& e, bool page_types, bool right_free);
    // Once a picture, before the context's update: the client's news, times, motion.
    void update(float width, float height);
    // The client's news with the menu closed: its answers and notices taken, said at the bottom.
    void news();

    // The player closes the menu: true if something unsaved is asked about first (close_menu once it is answered).
    bool ask_before_menu() { return ask_first(Leave::menu); }

    std::function<void()> focus_changed; // (the menu's highlight shown or hidden)
    std::function<void()> close_menu;

private:
    enum class Page { friend_, nick, report, request, account, code_have, code_new, code_in, add, friend_code, found, sent, others,
                      remove, erase, blocked, rename, create, made, letters, unsaved, discord, linked, nobody, login };
    enum class Leave { stay, page, panel, menu }; // (what closes once a question about unsaved changes is answered)
    // A page over the tabs, and what is typed or chosen on it.
    struct At {
        Page page;
        std::string id{}, name{}, text{}, bad{}, code{};
        int pic = 0, reason = -1;
        bool on = true;     // (report: block too)
        int letters = 0;        // (letters: which of the letter pages)
        std::string keys{};     // (and what is typed of a Chinese letter so far: chinese_picks' keys)
        std::size_t more = 0;   // (and how many letters to pick from were passed over)
        std::vector<net::FriendsList::Request> players{};
        int chosen = 0;
        float scroll = 0;
    };
    // What can be highlighted: a row of the list, or a button under it.
    struct Spot {
        std::string key;
        std::function<void()> press;
        std::vector<std::function<void()>> parts{}; // a row's own round buttons, or a grid's cells
        std::vector<bool> empty{};                  // (a grid's cells with nothing in them)
        bool grid = false, foot = false, field = false, hold = false;
        std::optional<bool> turned{}; // (a switch: on or off)
    };
    enum class Device { keys, pad, touch };

    // ---- making it ----
    void build();
    void header();
    void body(const net::FriendsClient::View& v);
    void tab_friends(const net::FriendsClient::View& v);
    void tab_me(const net::FriendsClient::View& v);
    void no_account(const net::FriendsClient::View& v);
    void page_body(const net::FriendsClient::View& v, At& at);
    std::string page_id() const;
    std::size_t spot(const std::string& key, std::function<void()> press);
    void row(const std::string& key, const std::string& cls, const std::string& inside, std::function<void()> press,
             std::vector<std::pair<std::string, std::function<void()>>> buttons = {});
    void act(const char* icon, const std::string& label, std::function<void()> press, const std::string& value = {}, const std::string& detail = {});
    void toggle(const char* icon, const std::string& label, bool on, const char* field);
    void section(const std::string& text);
    void words(const std::string& text, bool bad = false);
    void who(const std::string& name, int pic, const std::vector<std::string>& lines, const std::string& country = {});
    void centre(const char* icon, const std::string& title, const std::string& text);
    void field(const std::string& title, const std::string& text, const std::string& hint);
    void slots(const std::string& text, int groups, bool bad);
    void grid(const std::vector<std::string>& cells, std::function<void(const std::string&)> pick, const char* cls = "", const std::string& key = {});
    void code_keys();
    void login_ways();
    void start_discord();
    void letter_page(At& at);
    void letter_tab(int n);
    void chinese_way(int n);
    void letter_key(const std::string& what);
    std::vector<Pick> picks(const At& at) const;
    void place_text_input();
    void pictures(int chosen);
    void main_button(const char* icon, const std::string& label, std::function<void()> press, bool hold = false);
    void quiet_button(const std::string& label, std::function<void()> press);

    // ---- moving about ----
    void set_open(bool open, bool focus);
    void focus(bool on);
    void go(At at);
    void back();
    void close();
    bool unsaved() const;
    bool ask_first(Leave to);
    void left();
    void letters_done();
    void home(int tab); // (every page closed)
    void choose(int i, bool from_pointer = false);
    void show_chosen(bool scroll);
    void move(int d);
    void across(int d);
    void next_tab(int d);
    void press_chosen();
    void hold(bool on);
    bool key(const SDL_KeyboardEvent& k);
    bool button(int b);
    void type(const std::string& s);
    void rub_out();
    void paste();
    void answer(const net::FriendsClient::Answer& a);
    std::string error_text(const net::FriendsClient::Answer& a) const;
    void send_name();
    void send_code();
    bool typing_code() const;
    bool on_field() const;
    std::string* typed(); // (what the page's typing goes into)

    // The element under the pointer that does something, by what it is ("" none): kept over a rebuild.
    std::string hit() const;
    void click(const std::string& what);
    Rml::Element* el(const std::string& id) const;
    float dp(float v) const { return v * ratio_; }

    net::FriendsClient& client_;
    FriendsHost host_;
    Rml::Context* ctx_ = nullptr;
    Rml::ElementDocument* doc_ = nullptr;
    SDL_Window* window_ = nullptr;
    const std::set<std::string>* flags_ = nullptr;

    bool menu_ = false, open_ = false, focus_ = false, shown_ = false;
    int tab_ = 0;
    std::vector<At> pages_;
    Leave leave_ = Leave::stay;
    int tab_chosen_[2] = {0, 0};
    float tab_scroll_[2] = {0, 0};
    int cell_ = 0; // (the column in a grid, kept from row to row)
    Device device_ = Device::keys;
    bool field_tapped_ = false;
    std::string composing_;  // (what an input method is making, not in the name yet)
    SDL_Rect text_at_{};     // (where its list goes: under the box typed into)
    int way_ = 0;            // (how Chinese is typed: ChineseWay)
    bool simplified_ = false; // (and which Chinese letters are shown)
    int line_tab_ = 0;       // (the tab the line under them is at)
    std::unique_ptr<SwitchMotion> switches_;
    int letters_was_ = 0;    // (the letter page before: its tab's line slides from there)
    bool discord_on_ = false; // (a login with Discord on its way)
    std::string page_open_; // (Discord's page the browser was sent to)
    std::string busy_; // (an action asked for and not answered: the main button waits)

    net::FriendsClient::View view_;
    uint64_t seen_version_ = 0, news_version_ = 0;
    Clock::time_point built_at_{}, gone_at_{};
    bool dirty_ = true;
    float width_ = 0, height_ = 0, ratio_ = 1;
    bool square_ = false, keyboard_up_ = false;

    // What is shown now.
    std::string rml_, foot_, head_id_, page_, button_rml_;
    std::vector<Spot> spots_;
    std::vector<std::pair<std::string, std::string>> parts_shown_; // (each moving part: its element's id, its key)
    std::vector<std::pair<std::string, float>> was_;               // (key, top: before the last change)
    std::vector<std::string> moving_;
    Clock::time_point moving_until_{};
    int chosen_ = 0;

    // The pointer.
    std::string pressed_;
    bool pointer_down_ = false, dragging_ = false, moved_ = false;
    float drag_y_ = 0, drag_scroll_ = 0;
    Clock::time_point hold_from_{};
    bool holding_ = false;
    int stick_x_ = 0, stick_y_ = 0;
};

} // namespace ui
