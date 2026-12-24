// 18.7: a dotted name is resolved downwards from the class of the object first,
// and from the scope of the call if that fails.
class Cfg;
  int lim;
  function new(int lim);
    this.lim = lim;
  endfunction
endclass

class C;
  Cfg cfg = new(5);
  rand int x, y;
endclass

module top;
  C p = new;
  Cfg cfg = new(50);
  Cfg other = new(60);
  int ok;

  initial begin
    ok = p.randomize() with { x == cfg.lim; y == other.lim; };
    $display("ok=%0d x=%0d y=%0d", ok, p.x, p.y);
  end
endmodule
