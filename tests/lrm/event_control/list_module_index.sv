// 9.4.2.1 and 9.4.2.3: every term of these lists is a property or a method call,
// but a module variable selects the element of one, and others are the iff
// conditions.
typedef struct {
  int f;
  int g;
} pair_t;

class Item;
  int raw;
  pair_t s;
  logic [1:0] a [2] = '{2'b00, 2'b00};
  bit b;
  bit c;

  function int tens();
    return raw / 10;
  endfunction
endclass

module top;
  Item o = new;
  Item p = new;
  logic en = 1, en2 = 0;
  int i = 0;

  always @(posedge o.a[i] or negedge o.c) $display("list of edges at %0d", $time);

  always @(p.s.f iff en or posedge p.b iff en2 or p.tens() iff en)
    $display("list of iff at %0d", $time);

  initial begin
    #12 o.a[1] = 2'b01;  // not selected
    #1 i = 1;            // t=13, LSB 0 to 1
    #1 o.a[1] = 2'b00;
    #1 o.a[1] = 2'b10;   // not the LSB
    #1 o.a[1] = 2'b11;   // t=16
    #1 o.c = 1;
    #1 o.c = 0;          // t=18
    #1 o.a[0] = 2'b01;   // not selected

    #1 p.s.f = 1;        // t=20, en is 1
    #1 p.b = 1;          // en2 is 0
    #1 en = 0;
    en2 = 1;
    #1 p.s.f = 2;        // en is 0
    #1 p.raw = 12;       // en is 0
    #1 p.b = 0;          // not a posedge
    #1 p.b = 1;          // t=26, en2 is 1
    #1 en = 1;
    #1 p.raw = 15;       // same result
    #1 p.raw = 25;       // t=29
  end
endmodule
