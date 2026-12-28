// A dotted name whose first part is a method or task of the object does not resolve in the
// object, so the whole name is the caller's (18.7).
module t;
  class H;
    int v;
  endclass
  class C;
    rand int n;
    function int f();
      return 1;
    endfunction
    function H g();
      return null;
    endfunction
    task cfg();
    endtask
  endclass
  C c;
  H f, g, cfg;
  struct { int v; } s;
  int ret;
  initial begin
    c = new;
    f = new;
    g = new;
    cfg = new;
    f.v = 3;
    g.v = 4;
    cfg.v = 5;
    ret = c.randomize() with { n == f.v; };
    $display("function: %0d, %0d", ret, c.n);
    ret = c.randomize() with { n == g.v; };
    $display("handle function: %0d, %0d", ret, c.n);
    ret = c.randomize() with { n == cfg.v; };
    $display("task: %0d, %0d", ret, c.n);
  end
endmodule
