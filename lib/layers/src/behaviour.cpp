// Layer behaviour from layer names. See behaviour.h for the convention.
#include "behaviour.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>

static const char *KNOWN_PROPERTIES[] = {"rotate", "pivot"};

void Inputs::set(const char *name, float v) {
  for (auto &kv : values) if (kv.first == name) { kv.second = v; return; }
  values.push_back({name, v});
}

bool Inputs::get(const std::string &name, float &v) const {
  for (auto &kv : values) if (kv.first == name) { v = kv.second; return true; }
  return false;
}

static std::string trim(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char)s[a])) a++;
  while (b > a && isspace((unsigned char)s[b - 1])) b--;
  return s.substr(a, b - a);
}

static std::string lower(std::string s) {
  for (auto &c : s) c = (char)tolower((unsigned char)c);
  return s;
}

static int precedence(const std::string &op) {
  if (op == "neg") return 3;
  if (op == "*" || op == "/") return 2;
  return 1;   // + -
}

// Push an operator, first popping any that bind at least as tightly (unary minus is
// right-associative; binary operators are left-associative).
static void push_op(const std::string &op, std::vector<std::string> &ops, std::vector<std::string> &rpn) {
  while (!ops.empty() && ops.back() != "(" &&
         (op == "neg" ? precedence(ops.back()) > precedence(op) : precedence(ops.back()) >= precedence(op))) {
    rpn.push_back(ops.back());
    ops.pop_back();
  }
  ops.push_back(op);
}

// Shunting-yard: infix expression -> reverse Polish notation. Also accepts '*' and '/'
// (fine inside PDF layer names, just not in file names).
static bool compile(const std::string &src, const Inputs &inputs, std::vector<std::string> &rpn, std::string &err) {
  std::vector<std::string> ops;
  bool expect_operand = true;
  size_t i = 0;
  while (i < src.size()) {
    char c = src[i];
    if (isspace((unsigned char)c)) { i++; continue; }
    if (isdigit((unsigned char)c) || c == '.') {
      size_t j = i;
      while (j < src.size() && (isdigit((unsigned char)src[j]) || src[j] == '.')) j++;
      if (!expect_operand) push_op("*", ops, rpn);   // 2(…) or (…)3: implicit multiply
      rpn.push_back(src.substr(i, j - i));
      i = j;
      expect_operand = false;
    } else if (isalpha((unsigned char)c) || c == '_') {
      size_t j = i;
      while (j < src.size() && (isalnum((unsigned char)src[j]) || src[j] == '_')) j++;
      std::string name = lower(src.substr(i, j - i));
      float dummy;
      if (!inputs.get(name, dummy)) { err = "unknown input '" + name + "'"; return false; }
      if (!expect_operand) push_op("*", ops, rpn);   // 6seconds: implicit multiply
      rpn.push_back(name);
      i = j;
      expect_operand = false;
    } else if (c == '(') {
      if (!expect_operand) push_op("*", ops, rpn);   // 2(knob+1): implicit multiply
      ops.push_back("(");
      expect_operand = true;
      i++;
    } else if (c == ')') {
      while (!ops.empty() && ops.back() != "(") { rpn.push_back(ops.back()); ops.pop_back(); }
      if (ops.empty()) { err = "unbalanced ')'"; return false; }
      ops.pop_back();
      i++;
      expect_operand = false;
    } else if (c == '+' || c == '-' || c == '*' || c == '/') {
      std::string op(1, c);
      if (expect_operand) {
        if (c == '-') op = "neg";
        else if (c == '+') { i++; continue; }
        else { err = std::string("unexpected '") + c + "'"; return false; }
      }
      push_op(op, ops, rpn);
      i++;
      expect_operand = true;
    } else {
      err = std::string("unexpected '") + c + "'";
      return false;
    }
  }
  if (expect_operand) { err = rpn.empty() ? "empty expression" : "expression ends with an operator"; return false; }
  while (!ops.empty()) {
    if (ops.back() == "(") { err = "unbalanced '('"; return false; }
    rpn.push_back(ops.back());
    ops.pop_back();
  }
  return true;
}

Behaviour parse_behaviour(const std::string &name, const Inputs &inputs) {
  Behaviour b;
  size_t open = name.find('{');
  size_t close = name.rfind('}');
  if (open == std::string::npos) { b.display_name = trim(name); return b; }
  b.display_name = trim(name.substr(0, open));
  if (close == std::string::npos || close < open) { b.errors.push_back("missing '}'"); return b; }
  std::string body = name.substr(open + 1, close - open - 1);
  size_t start = 0;
  while (start <= body.size()) {
    size_t semi = body.find(';', start);
    std::string part = trim(body.substr(start, semi == std::string::npos ? std::string::npos : semi - start));
    start = semi == std::string::npos ? body.size() + 1 : semi + 1;
    if (part.empty()) continue;
    size_t colon = part.find('=');
    if (colon == std::string::npos) colon = part.find(':');
    if (colon == std::string::npos) { b.errors.push_back("'" + part + "': expected property=value"); continue; }
    Binding bind;
    bind.property = lower(trim(part.substr(0, colon)));
    bool known = false;
    for (const char *p : KNOWN_PROPERTIES) known |= bind.property == p;
    if (!known) { b.errors.push_back("unknown property '" + bind.property + "'"); continue; }
    if (bind.property == "pivot") {   // pivot=x,y in canvas pixels
      std::string v = part.substr(colon + 1);
      char *end;
      float x = strtof(v.c_str(), &end);
      const char *p = end;
      while (*p == ' ') p++;
      if (end == v.c_str() || *p != ',') { b.errors.push_back("pivot: expected pivot=x,y"); continue; }
      float y = strtof(p + 1, &end);
      while (*end == ' ') end++;
      if (end == p + 1 || *end) { b.errors.push_back("pivot: expected pivot=x,y"); continue; }
      b.has_pivot = true;
      b.pivot_x = x;
      b.pivot_y = y;
      continue;
    }
    std::string err;
    if (!compile(part.substr(colon + 1), inputs, bind.rpn, err)) { b.errors.push_back(bind.property + ": " + err); continue; }
    b.bindings.push_back(bind);
  }
  return b;
}

bool evaluate(const Binding &b, const Inputs &inputs, float &out) {
  std::vector<float> st;
  for (const std::string &t : b.rpn) {
    if (t == "neg") {
      if (st.empty()) return false;
      st.back() = -st.back();
    } else if (t == "+" || t == "-" || t == "*" || t == "/") {
      if (st.size() < 2) return false;
      float y = st.back(); st.pop_back();
      float &x = st.back();
      if (t == "+") x += y;
      else if (t == "-") x -= y;
      else if (t == "*") x *= y;
      else x = y != 0 ? x / y : 0;
    } else if (isdigit((unsigned char)t[0]) || t[0] == '.') {
      st.push_back((float)atof(t.c_str()));
    } else {
      float v;
      if (!inputs.get(t, v)) return false;
      st.push_back(v);
    }
  }
  if (st.size() != 1) return false;
  out = st[0];
  return true;
}

float property_value(const Behaviour &b, const char *property, const Inputs &inputs) {
  float sum = 0, v;
  for (const Binding &bind : b.bindings)
    if (bind.property == property && evaluate(bind, inputs, v)) sum += v;
  return sum;
}

