#include "agents.h"

#include <algorithm>

#include "platform.h"

using Lock = std::lock_guard<std::mutex>;

static const char* kNames[] = {"Hermes", "Claude"};
static Agent agentOf(const Chat& c) { return c.agent == kNames[0] ? Agent::Hermes : Agent::Claude; }

void AgentHub::add(Agent a, AgentLink& link) {
  Lock l(m_.mutex);
  links_[(int)a] = &link;
  state(a) = LinkState::Offline;
  rebuild();
}

AgentLink* AgentHub::selected() { return m_.chat < (int)m_.chats.size() ? links_[(int)agentOf(m_.chats[m_.chat])] : nullptr; }

// Puts the chats of all agents in one row. The chat on the screen stays there as long as it exists.
void AgentHub::rebuild() {
  std::string id;
  Agent agent = Agent::Hermes;
  bool had = m_.chat < (int)m_.chats.size();
  if (had) id = m_.chats[m_.chat].id, agent = agentOf(m_.chats[m_.chat]);
  m_.chats.clear();
  for (int i = 0; i < kCount; i++) {
    if (!links_[i]) continue;
    if (chats_[i].empty()) m_.chats.push_back({i == 0 ? "h" : "c", kNames[i], ""});  // shows how the link is doing
    m_.chats.insert(m_.chats.end(), chats_[i].begin(), chats_[i].end());
  }
  auto find = [&](auto test) {
    auto it = std::find_if(m_.chats.begin(), m_.chats.end(), test);
    m_.chat = it - m_.chats.begin();
    return it != m_.chats.end();
  };
  bool same = find([&](const Chat& c) { return c.id == id; });
  // While the user reads back a sentence, it must not end up in another chat.
  if (had && !same && m_.talk != Talk::None) {
    m_.talk = Talk::None;
    m_.toast = "That chat was closed";
  }
  bool stay = same && (picked_ || m_.talk != Talk::None || state(agent) == LinkState::Online);
  if (!stay && !(picked_ && find([&](const Chat& c) { return agentOf(c) == agent; })) &&
      !find([&](const Chat& c) { return state(agentOf(c)) == LinkState::Online && c.id.size() > 1; }) &&
      !find([&](const Chat& c) { return c.id == id; }))
    m_.chat = 0;
  openChat();
  m_.changed();
}

void AgentHub::openChat() {
  std::string id = m_.chat < (int)m_.chats.size() ? m_.chats[m_.chat].id : "";
  if (id == openId_) return;
  openId_ = id;
  m_.lines.clear();
  if (id.size() > 1 && m_.link() == LinkState::Online) selected()->open(id);
}

// ---- For the UI

void AgentHub::selectChat(int step) {
  Lock l(m_.mutex);
  int n = m_.chats.size();
  if (n < 2 || m_.talk != Talk::None) return;
  m_.chat = (m_.chat + step + n) % n;
  picked_ = true;
  openChat();
  m_.changed();
}

void AgentHub::startListening() {
  Lock l(m_.mutex);
  if (m_.talk == Talk::Listening || m_.talk == Talk::Reading) return;
  m_.changed();
  AgentLink* link = selected();
  if (!link) {
    m_.toast = "No agents set up yet";
  } else if (m_.link() != LinkState::Online) {
    m_.toast = m_.chats[m_.chat].agent + " is not connected";
  } else if (m_.chats[m_.chat].id.size() < 2) {
    m_.toast = "There is no open chat";
  } else {
    m_.talk = Talk::Listening;
    m_.heard.clear();
    recorder_ = link;
    picked_ = true;  // from now on this is the user's chat, also after a lost connection
    link->recordStart(++take_);
  }
}

void AgentHub::pushAudio(const int16_t* s, size_t n) {
  AgentLink* link;
  {
    Lock l(m_.mutex);
    link = recorder_;
  }
  if (link) link->recordAudio(s, n);
}

void AgentHub::stopListening() {
  Lock l(m_.mutex);
  if (m_.talk != Talk::Listening) return;
  m_.talk = Talk::Reading;
  readAt_ = plat::ms();
  recorder_->recordEnd();
  m_.changed();
}

void AgentHub::sendHeard() {
  Lock l(m_.mutex);
  AgentLink* link = selected();
  if (m_.talk != Talk::Review || !link) return;
  m_.changed();
  Chat& chat = m_.chats[m_.chat];
  if (m_.link() != LinkState::Online) {  // keep the text, so it can be sent once the link is back
    m_.toast = chat.agent + " is not connected";
    return;
  }
  m_.talk = Talk::None;
  chat.busy = true;  // the agent confirms this in a moment
  link->send(chat.id, m_.heard);
}

void AgentHub::say(const std::string& text) {
  Lock l(m_.mutex);
  AgentLink* link = selected();
  if (m_.talk != Talk::None || !link) return;
  m_.changed();
  Chat& chat = m_.chats[m_.chat];
  if (m_.link() != LinkState::Online) {
    m_.toast = chat.agent + " is not connected";
    return;
  }
  chat.busy = true;
  link->send(chat.id, text);
}

void AgentHub::cancelTalk() {
  Lock l(m_.mutex);
  m_.talk = Talk::None;
  take_++;
  if (recorder_) recorder_->recordCancel();
  recorder_ = nullptr;
  m_.changed();
}

void AgentHub::answer(const std::string& id, bool allow) {
  Lock l(m_.mutex);
  for (int i = 0; i < kCount; i++) {
    auto it = std::find_if(asks_[i].begin(), asks_[i].end(), [&](const Ask& a) { return a.id == id; });
    if (it == asks_[i].end()) continue;
    asks_[i].erase(it);
    links_[i]->answer(id, allow);
  }
  m_.asks.erase(std::remove_if(m_.asks.begin(), m_.asks.end(), [&](const Ask& a) { return a.id == id; }), m_.asks.end());
  m_.changed();
}

// ---- For the links

void AgentHub::lost(Agent a, bool denied, const std::string& why) {
  Lock l(m_.mutex);
  (a == Agent::Hermes ? m_.hermesWhy : m_.claudeWhy) = why;
  state(a) = denied ? LinkState::Denied : LinkState::Offline;
  asks_[(int)a].clear();
  for (Chat& c : chats_[(int)a]) c.busy = false;
  bool open = m_.chat < (int)m_.chats.size() && agentOf(m_.chats[m_.chat]) == a;
  if (open && (m_.talk == Talk::Listening || m_.talk == Talk::Reading)) {
    m_.talk = Talk::None;
    m_.toast = std::string("Lost the connection to ") + kNames[(int)a];
  }
  if (open) openId_.clear();  // read it again when the agent is back
  if (recorder_ == links_[(int)a]) recorder_ = nullptr;
  m_.asks = asks_[0];
  m_.asks.insert(m_.asks.end(), asks_[1].begin(), asks_[1].end());
  rebuild();
}

void AgentHub::setChats(Agent a, std::vector<Chat> chats, const std::string& was, const std::string& now) {
  Lock l(m_.mutex);
  if (state(a) != LinkState::Online) {
    state(a) = LinkState::Online;
    openId_.clear();
  }
  chats_[(int)a] = std::move(chats);
  if (!was.empty() && openId_ == was) {
    openId_ = now;
    m_.chats[m_.chat].id = now;
  }
  rebuild();
}

void AgentHub::setLines(const std::string& chat, std::vector<ChatLine> lines) {
  Lock l(m_.mutex);
  if (chat != openId_) return;
  m_.lines = std::move(lines);
  m_.changed();
}

void AgentHub::setAsks(Agent a, std::vector<Ask> asks) {
  Lock l(m_.mutex);
  asks_[(int)a] = std::move(asks);
  m_.asks = asks_[0];
  m_.asks.insert(m_.asks.end(), asks_[1].begin(), asks_[1].end());
  m_.changed();
}

void AgentHub::heard(int take, const std::string& text) {
  Lock l(m_.mutex);
  if (m_.talk != Talk::Reading || take != take_) return;
  m_.heard = text;
  m_.talk = text.empty() ? Talk::None : Talk::Review;
  if (text.empty()) m_.toast = "I did not hear any words", m_.heardNothing = true;
  m_.changed();
}

void AgentHub::failed(Agent a, const std::string& message) {
  Lock l(m_.mutex);
  m_.toast = message;
  if (m_.talk == Talk::Reading && recorder_ == links_[(int)a]) m_.talk = Talk::None;
  m_.changed();
}

void AgentHub::checkReading(Agent a, uint32_t limitMs) {
  Lock l(m_.mutex);
  if (m_.talk != Talk::Reading || recorder_ != links_[(int)a] || plat::ms() - readAt_ < limitMs) return;
  m_.talk = Talk::None;
  m_.toast = "The speech recognition did not answer";
  m_.changed();
}
