// The arguments of a call are not part of the dotted name that calls it: the object's cfg.f
// resolves, so a missing argument is an error, though the caller's cfg has no f (18.7).
module t;
  class A;
    function int f(int a);
      return a;
    endfunction
  endclass
  class Env;
    int other;
  endclass
  class C;
    rand int x;
    A cfg;
  endclass

  C c;
  Env cfg;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { x == cfg.f(); });
  end
endmodule
