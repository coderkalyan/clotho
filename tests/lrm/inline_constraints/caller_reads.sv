// State of the caller's of several shapes: a part of a vector wider than 64 bits, an element
// of an associative array, a member and a part of a packed struct, and a member of a virtual
// interface, read through two handles in turn (18.3, 18.5, 18.7, 25.9).
interface bus;
  int level;
endinterface

module t;
  class C;
    rand int x;
    function int from(virtual bus vif);
      return randomize() with { x == vif.level; };
    endfunction
  endclass

  typedef struct packed {
    bit [7:0] hi;
    bit [7:0] lo;
  } pair_t;

  bus a();
  bus b();
  C c;
  bit [99:0] wide = 100'h8_0000_0000_0000_0000_0000_0041;
  int table_of[string];
  pair_t pair = 16'h1234;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == wide[99:92]; };
    $display("%0d %0d", ret, c.x);
    ret = c.randomize() with { x == wide[7:0]; };
    $display("%0d %0d", ret, c.x);
    table_of["k"] = 77;
    ret = c.randomize() with { x == table_of["k"]; };
    $display("%0d %0d", ret, c.x);
    ret = c.randomize() with { x == pair.hi; };
    $display("%0d %0d", ret, c.x);
    ret = c.randomize() with { x == pair[7:4]; };
    $display("%0d %0d", ret, c.x);
    a.level = 11;
    b.level = 22;
    ret = c.from(a);
    $display("%0d %0d", ret, c.x);
    ret = c.from(b);
    $display("%0d %0d", ret, c.x);
  end
endmodule
