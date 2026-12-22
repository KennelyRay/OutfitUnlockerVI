// The Browse tab: live search, combinable filters (character, category, status) and the result list. Only the rows on
// screen are built, so thousands of items cost no more than fifteen.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "ui.h"

namespace wu::browse {

void onMenuOpen();  // the character filter follows the lead being played
int count();
bool selectable(int i);
ui::Row row(int i);
int headerRows();   // rows above the results
void type(const std::string& utf8);  // text typed while the Browse tab is shown
bool backspace();   // FALSE when the search box is already empty
// The search's words, lower-case: an item is listed when its name, id or key has every one of them, in any order
// ("jacket tan" finds "Canvas Chore Jacket (Tan)"); "grey" and "gray" find each other. Empty when there is no search.
const std::vector<std::string>& searchWords();
// Where WORDS show in TEXT (byte offset, length), for highlighting the matches in a row's name. Script thread.
std::vector<std::pair<size_t, size_t>> matches(const std::string& text, const std::vector<std::string>& words);
// The row that shows item KEY (its colour picked, when its row groups colours), or -1 when the list doesn't have it.
int rowOfItem(uint32_t key);
// The filters, search and sort, remembered between sessions in menu-state.ini ([browse]).
void saveState(const std::wstring& ini);
void loadState(const std::wstring& ini);

}  // namespace wu::browse
