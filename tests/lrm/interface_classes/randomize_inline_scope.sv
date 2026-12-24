interface class I;
endclass

class C implements I;
  rand int x;
  constraint cx { x == 7; }
endclass

module top;
  C c;
  I i;
  int x;
  int ok;
  initial begin
    c = new;
    i = c;
    x = 3;
    ok = i.randomize() with { x == 3; };
    $display("ok=%0d c.x=%0d x=%0d", ok, c.x, x);
  end
endmodule
