// The first loop variable is the unpacked dimension (0, 1) and the second the
// packed one (2, 3). Index 2 is the more significant half of an element: v[0]
// holds {0, 1} and v[1] holds {2, 3}.
module top;
  class C;
    rand bit [2:3][1:0] v[2];
    constraint c { foreach (v[i, p]) v[i][p] == 2 * i + p - 2; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d v[0]=%b v[1]=%b", ok, c.v[0], c.v[1]);
  end
endmodule
