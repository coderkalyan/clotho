// A dotted name is the object's only if all of it resolves there. The object's cfg has no
// max, so cfg.max is the caller's, while cfg.min is the object's (18.7).
module t;
  typedef struct { int min; } part_t;
  typedef struct { int min; int max; } whole_t;

  class C;
    rand bit [15:0] x;
    part_t cfg;
  endclass

  C c;
  whole_t cfg;
  int ret;

  initial begin
    c = new;
    c.cfg.min = 10;
    cfg.min = 50;
    cfg.max = 90;
    ret = c.randomize() with { x == cfg.max; };
    $display("cfg.max: %0d, %0d", ret, c.x);
    ret = c.randomize() with { x == cfg.min; };
    $display("cfg.min: %0d, %0d", ret, c.x);
  end
endmodule
