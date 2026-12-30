// A dotted name that the object does not resolve as a whole is the caller's, also where a
// macro produces part of it (18.7, 22.5.1).
`define F max
`define GET(s, f) s.f
module t;
  typedef struct { int max; } S;
  class O;
    int u;
  endclass
  class C;
    rand bit [7:0] x, y;
    O cfg;
  endclass

  C c = new;
  S cfg;
  int ret;

  initial begin
    cfg.max = 9;
    ret = c.randomize() with { x == cfg.`F; y == `GET(cfg, max) + 1; };
    $display("%0d %0d %0d", ret, c.x, c.y);
  end
endmodule
