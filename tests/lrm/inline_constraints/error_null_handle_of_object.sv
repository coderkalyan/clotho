// cfg.lim resolves in the object, so it is the object's also while that handle is null. The
// access is an evaluation error, and the caller's cfg is not used instead (18.5.12, 18.6.3,
// 18.7).
module t;
  class Cfg;
    int lim;
  endclass

  class C;
    rand bit [15:0] x;
    Cfg cfg;
  endclass

  C c;
  Cfg cfg;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    cfg = new;
    cfg.lim = 200;
    ret = c.randomize() with { x == cfg.lim; };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
