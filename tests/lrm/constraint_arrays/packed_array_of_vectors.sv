// With one loop variable, the loop over a packed array of two 3-bit vectors has
// two iterations, and p[i] is a whole vector. p[0] = 5 is the more significant
// one because the range is [0:1].
module top;
  class C;
    rand bit [0:1][4:2] p;
    constraint c { foreach (p[i]) p[i] == i + 5; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d p=%b", ok, c.p);
  end
endmodule
