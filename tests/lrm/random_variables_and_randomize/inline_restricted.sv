// 18.7: in a restricted inline block only names that begin with a listed
// identifier are looked up in the class of the object. local:: names the scope
// of the call even for a listed identifier.
class Cfg;
  int lim;
  function new(int lim);
    this.lim = lim;
  endfunction
endclass

class C;
  rand int x;
  int y = 5;
  Cfg cfg = new(6);
endclass

module top;
  C p = new;
  int x = 77;
  int y = 50;
  Cfg cfg = new(60);
  int ok;

  initial begin
    ok = p.randomize() with (x) { x == y; };
    $display("(x) y: ok=%0d x=%0d", ok, p.x);
    ok = p.randomize() with (x, y) { x == y; };
    $display("(x, y) y: ok=%0d x=%0d", ok, p.x);
    ok = p.randomize() with (x) { x == cfg.lim; };
    $display("(x) cfg.lim: ok=%0d x=%0d", ok, p.x);
    ok = p.randomize() with (x, cfg) { x == cfg.lim; };
    $display("(x, cfg) cfg.lim: ok=%0d x=%0d", ok, p.x);
    ok = p.randomize() with (x) { x == local::x; };
    $display("(x) local::x: ok=%0d x=%0d", ok, p.x);
  end
endmodule
