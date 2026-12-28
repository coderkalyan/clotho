// With one loop variable, the loop over a packed array of two 3-bit vectors has
// two iterations, and p[i] is a whole vector.
module top;
  class C;
    rand bit [1:0][2:0] p;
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
