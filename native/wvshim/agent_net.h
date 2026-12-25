// The way out of an agent's browser: a proxy inside goodnet, on 127.0.0.1 and a port Windows picks,
// that every request of the agent's environment goes through (its pages, their frames, scripts,
// workers and WebSockets, and downloads). It looks a name up itself, once, judges the addresses and
// connects to one it judged, so a public name that stands for this PC or its network reaches
// nothing, also when what the name stands for changes between two requests.
#ifndef WVSHIM_AGENT_NET_H
#define WVSHIM_AGENT_NET_H

#include <cstdint>
#include <memory>
#include <string>

// Whether an address is this PC's or a private network's. words are the eight 16-bit groups of an
// IPv6 address; an IPv4 address carried in one is judged as itself.
bool ipv4_local(uint32_t address);
bool ipv6_local(const uint16_t words[8]);

// How a host is judged by its text alone (wvshim.cpp).
enum class HostKind { Public, Local, Invalid };
HostKind host_kind(const std::wstring& host);

struct AgentNet;

// The proxy for the browser of a profile folder; null when it could not start. The browser of a
// folder can come back after it went, so the same proxy is given again until agent_net_end.
std::shared_ptr<AgentNet> agent_net_join(const std::wstring& folder);
// Lets go of it. True when nobody else holds it: the caller then calls agent_net_end after a while.
bool agent_net_leave(const std::shared_ptr<AgentNet>& net);
// Stops it, unless somebody joined it again.
void agent_net_end(const std::shared_ptr<AgentNet>& net);

int agent_net_port(const std::shared_ptr<AgentNet>& net);
// The engine's browser process, as the engine names it: this process and those it started may connect.
// The engine can start itself again as a child of the shell, so the family tree alone does not say.
void agent_net_engine(const std::shared_ptr<AgentNet>& net, unsigned long pid);
// Whether this PC and its network may be reached. Turned off, connections to them end.
void agent_net_allow_local(const std::shared_ptr<AgentNet>& net, bool on);
// Whether a connection to "host:port" was refused as local since then (GetTickCount64). It is noted
// before the browser hears of it.
bool agent_net_refused(const std::shared_ptr<AgentNet>& net, const std::wstring& target, uint64_t since);

#endif
