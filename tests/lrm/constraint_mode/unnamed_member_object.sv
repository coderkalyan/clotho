// The rand member kid is a separate object, so the unnamed call on outer object o
// turns off d and leaves c on. Blocks c and d contradict each other.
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
    o.constraint_mode(0);
    $display("%0d %0d", o.d.constraint_mode(), o.kid.c.constraint_mode());
    ok = o.randomize();
    $display("ok=%0d v=%0d", ok, o.kid.v);
    $finish;
  end
endmodule
