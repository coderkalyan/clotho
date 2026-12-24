interface class I;
endclass

class C implements I;
  rand int x, y;
  constraint five { x == 5; }
  constraint six { x == 6; }
endclass

module top;
  C c;
  I i;
  int ok;
  initial begin
    c = new;
    i = c;
    c.y = 77;
    c.y.rand_mode(0);
    c.six.constraint_mode(0);
    ok = i.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, c.x, c.y);
  end
endmodule
