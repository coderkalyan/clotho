// 9.4.2 with 6.4: a property, or a part of one, of any singular type is an event
// when its value changes, and only then.
typedef enum {IDLE, BUSY} state_t;

typedef struct {
  int f;
  int g;
} pair_t;

class Item;
  real r;
  shortreal sr;
  string str;
  state_t state;
  Item peer;
  pair_t s;
  int a [2];
endclass

module top;
  Item o = new;
  Item p = new;
  string text = "ab";

  always @(o.r) $display("real at %0d", $time);
  always @(o.sr) $display("shortreal at %0d", $time);
  always @(o.str) $display("string at %0d", $time);
  always @(o.state) $display("enum at %0d", $time);
  always @(o.peer) $display("handle at %0d", $time);
  always @(o.s.f) $display("structure member at %0d", $time);
  always @(o.a[1]) $display("array element at %0d", $time);

  initial begin
    #1 o.r = 0.25;     // t=1
    #1 o.r = 0.25;
    #1 o.sr = 0.25;    // t=3
    #1 o.sr = 0.25;
    #1 o.str = "ab";   // t=5
    #1 o.str = text;   // equal characters
    #1 o.state = BUSY; // t=7
    #1 o.state = BUSY;
    #1 o.peer = p;     // t=9
    #1 o.peer = p;
    #1 o.s.f = 1;      // t=11
    #1 o.s.g = 1;
    #1 o.a[1] = 1;     // t=13
    #1 o.a[0] = 1;
  end
endmodule
