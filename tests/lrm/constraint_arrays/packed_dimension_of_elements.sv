// The first loop variable is the unpacked dimension and the second the packed
// one: v[0] holds {1, 0} and v[1] holds {3, 2}.
module top;
  class C;
    rand bit [1:0][1:0] v[2];
    constraint c { foreach (v[i, p]) v[i][p] == 2 * i + p; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d v[0]=%b v[1]=%b", ok, c.v[0], c.v[1]);
  end
endmodule
