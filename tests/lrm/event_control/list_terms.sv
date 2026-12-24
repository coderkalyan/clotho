// 9.4.2.1: any expression that is an event by itself is one in a list as well,
// also where the list mixes properties with a module signal and a named event.
typedef struct {
  int f;
  int g;
} pair_t;

class Item;
  int raw;
  int x;
  pair_t s;
  real r;
  string str;

  function int tens();
    return raw / 10;
  endfunction
endclass

module top;
  Item o = new;
  logic sig = 0;
  string text = "a";
  event ev;

  always @(o.tens() or o.x or o.s.f or o.r or o.str or sig or ev)
    $display("mixed list at %0d", $time);

  initial begin
    #1 o.raw = 12;    // t=1
    #1 o.x = 1;       // t=2
    #1 o.s.f = 1;     // t=3
    #1 o.r = 0.25;    // t=4
    #1 o.str = "a";   // t=5
    #1 sig = 1;       // t=6
    #1 -> ev;         // t=7
    #1 o.s.g = 1;     // another member
    #1 o.x = 1;       // same value
    #1 o.r = 0.25;    // same value
    #1 o.str = text;  // equal characters
  end
endmodule
