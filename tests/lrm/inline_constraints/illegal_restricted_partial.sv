// A dotted name that begins with a listed identifier has to resolve in the object. The
// caller's cfg.max is not used, although the object's cfg has no max.
module t;
  typedef struct { int min; } part_t;
  typedef struct { int min; int max; } whole_t;

  class C;
    rand bit [15:0] x;
    part_t cfg;
  endclass

  C c;
  whole_t cfg;
  initial begin
    c = new;
    $display("%0d", c.randomize() with (x, cfg) { x == cfg.max; });
  end
endmodule
