#pragma once
// Layer behaviour from layer names (PDF layer names and PNG file names alike).
//
// The syntax avoids every character that Windows, macOS or Linux forbid in file names
// (< > : " / \ | ? *), so the same name works as a PNG file name:
//
//     Red square {rotate=1knob; pivot=70,270}
//     Yellow triangle {rotate=-6seconds; pivot=275,155}
//     Background                                  (no braces: the layer stays still)
//
// The text before '{' is the display name. Inside: property=value, separated by ';'.
//
// Properties:
//   rotate=<expression>   degrees, counter-clockwise positive, about the pivot
//   pivot=<x>,<y>         canvas pixels from the top-left (y down); default: page centre
//
// Expressions: numbers, inputs, + - and brackets. A number written next to an input (or a
// bracket) multiplies it: 1knob, -6seconds, 0.5(knob+seconds). There is no '*' or '/'
// (not allowed in file names): use decimals instead of dividing.
//
// Inputs are supplied by the firmware at run time (see Inputs). Unknown names or properties
// are reported as errors and that part of the name is ignored.
#include <string>
#include <vector>

struct Inputs {
  std::vector<std::pair<std::string, float>> values;   // name -> current value
  void set(const char *name, float v);
  bool get(const std::string &name, float &v) const;
};

struct Binding {
  std::string property;
  std::vector<std::string> rpn;   // expression in reverse Polish notation
};

struct Behaviour {
  std::string display_name;
  std::vector<Binding> bindings;
  bool has_pivot = false;
  float pivot_x = 0, pivot_y = 0;
  std::vector<std::string> errors;
  bool moves() const { return !bindings.empty(); }
};

// Parse a layer name. `inputs` lists the valid input names (values ignored).
Behaviour parse_behaviour(const std::string &layer_name, const Inputs &inputs);

// Evaluate one binding. Returns false if it can't be evaluated.
bool evaluate(const Binding &b, const Inputs &inputs, float &out);

// Sum of a property's bindings for the current inputs (0 if none).
float property_value(const Behaviour &b, const char *property, const Inputs &inputs);
