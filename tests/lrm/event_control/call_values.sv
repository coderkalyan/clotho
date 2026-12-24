// 9.4.2: a method's result, whatever its type and the types it reads, and an
// expression over several members, is an event when its value changes, not
// whenever an operand does.
typedef struct {
  int f;
  int g;
} pair_t;

class Item;
  int v;
  pair_t s;
  int q [$];
  string name;
  real r;

  function string level();
    if (v > 4) return "high";
    return "low";
  endfunction

  function real scaled();
    return (v / 2) * 0.25;
  endfunction

  function int tens();
    return s.f / 10;
  endfunction

  function int length();
    return name.len();
  endfunction

  function bit over();
    return r > 0.5;
  endfunction
endclass

module top;
  Item a = new;
  Item b = new;
  Item c = new;
  Item d = new;
  Item e = new;
  Item g = new;
  Item h = new;
  Item k = new;
  Item o = new;

  always @(a.level()) $display("string method at %0d", $time);
  always @(b.scaled()) $display("real method at %0d", $time);
  always @(c.tens()) $display("method of a structure property at %0d", $time);
  always @(d.v + e.v) $display("sum over two objects at %0d", $time);
  always @(k.v > 1) $display("comparison at %0d", $time);
  always @(o.q.size()) $display("size of a queue property at %0d", $time);
  always @(g.length()) $display("method of a string property at %0d", $time);
  always @(h.over()) $display("method of a real property at %0d", $time);

  initial begin
    #1 a.v = 1;           // still "low"
    #1 a.v = 5;           // t=2
    #1 b.v = 1;           // still 0.0
    #1 b.v = 2;           // t=4, 0.0 to 0.25
    #1 c.s.g = 50;        // another member
    #1 c.s.f = 5;         // still 0
    #1 c.s.f = 12;        // t=7
    #1 d.v = 1;           // t=8
    #1 e.v = 1;           // t=9
    #1 k.v = 1;           // still false
    #1 k.v = 2;           // t=11
    #1 k.v = 3;           // still true
    #1 o.q.push_back(7);  // t=13
    #1 o.q[0] = 8;        // same size
    #1 g.name = "abc";    // t=15
    #1 g.name = "xyz";    // same length
    #1 h.r = 0.25;        // still false
    #1 h.r = 0.75;        // t=18
  end
endmodule
