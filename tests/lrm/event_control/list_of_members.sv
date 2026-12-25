// 9.4.2.1 and 9.4.2.3: any expression that is an event by itself is one in a
// list as well, with its own edge and its own iff. Every list here names only
// properties; list_terms and list_module_index also name module items.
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
  logic [1:0] a [2] = '{2'b00, 2'b00};
  int i;
  bit b;
  bit c;
  bit en = 1;
  bit en2 = 0;

  function int tens();
    return raw / 10;
  endfunction
endclass

module top;
  Item o = new;
  Item p = new;
  string text = "a";

  always @(o.tens() or o.x or o.s.f or o.r or o.str)
    $display("mixed list at %0d", $time);

  always @(posedge o.a[o.i] or negedge o.c) $display("list of edges at %0d", $time);

  always @(p.s.f iff p.en or posedge p.b iff p.en2 or p.tens() iff p.en)
    $display("list of iff at %0d", $time);

  initial begin
    #1 o.raw = 12;      // t=1
    #1 o.x = 1;         // t=2
    #1 o.s.f = 1;       // t=3
    #1 o.r = 0.25;      // t=4
    #1 o.str = "a";     // t=5
    #1 o.s.g = 1;       // another member
    #1 o.x = 1;         // same value
    #1 o.r = 0.25;      // same value
    #1 o.str = text;    // equal characters

    #1 o.a[1] = 2'b01;  // not selected
    #1 o.i = 1;         // t=11, LSB 0 to 1
    #1 o.a[1] = 2'b00;
    #1 o.a[1] = 2'b10;  // not the LSB
    #1 o.a[1] = 2'b11;  // t=14
    #1 o.c = 1;
    #1 o.c = 0;         // t=16
    #1 o.a[0] = 2'b01;  // not selected

    #1 p.s.f = 1;       // t=18, en is 1
    #1 p.b = 1;         // en2 is 0
    #1 p.en = 0;
    p.en2 = 1;
    #1 p.s.f = 2;       // en is 0
    #1 p.raw = 12;      // en is 0
    #1 p.b = 0;         // not a posedge
    #1 p.b = 1;         // t=24, en2 is 1
    #1 p.en = 1;
    #1 p.raw = 15;      // same result
    #1 p.raw = 25;      // t=27
  end
endmodule
