// Randomizing outer also solves the active constraints of its rand member kid
// (18.5.8). Blocks c and d contradict each other.
class Inner;
  rand int v;
  constraint c { v == 3; }
endclass

class Outer;
  rand Inner kid;
  constraint d { kid.v == 5; }

  function new();
    kid = new;
  endfunction
endclass

module top;
  Outer o;
  int ok;
  initial begin
    o = new;
    ok = o.randomize();
    $display("on: ok=%0d", ok);
    o.kid.c.constraint_mode(0);
    $display("%0d %0d", o.kid.c.constraint_mode(), o.d.constraint_mode());
    ok = o.randomize();
    $display("off: ok=%0d v=%0d", ok, o.kid.v);
    $finish;
  end
endmodule
