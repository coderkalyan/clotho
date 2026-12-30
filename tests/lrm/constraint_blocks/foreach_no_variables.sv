// A foreach with no loop variable iterates no dimension, so its constraint set applies
// once, whatever the array holds (18.5.7.1).
module top;
  class C;
    int aa[2];
    int m[2][3];
    int d[];
    rand bit [2:0] x, y, z;
    constraint a { foreach (aa[]) x == 7; }
    constraint b { foreach (m[,]) y == 6; }
    constraint c { foreach (d[]) z == 5; }
  endclass

  C o;
  int fails;

  initial begin
    o = new;
    repeat (50)
      if (o.randomize() != 1 || o.x != 7 || o.y != 6 || o.z != 5) fails++;
    $display("fails=%0d", fails);
  end
endmodule
