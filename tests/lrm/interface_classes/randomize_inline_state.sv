interface class I;
endclass

class C implements I;
  rand int x;
  constraint cx { x == 7; }
endclass

module top;
  C c;
  I i;
  int level;
  int ok;
  initial begin
    c = new;
    i = c;
    level = 1;
    ok = i.randomize() with { level > 0; };
    $display("level=1 ok=%0d", ok);
    level = 0;
    ok = i.randomize() with { level > 0; };
    $display("level=0 ok=%0d", ok);
  end
endmodule
