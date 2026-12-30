// 18.4: a constraint on one element fixes that element only. The size is not
// constrained, so it does not change, and all other elements are drawn.
module top;
  class C;
    rand int d[];
  endclass

  C p = new;
  int ok, drawn;

  initial begin
    p.d = new[6];
    ok = p.randomize() with { d[1] == 7; };
    foreach (p.d[i]) if (i != 1 && p.d[i] != 0) drawn++;
    $display("ok=%0d size=%0d d[1]=%0d others drawn=%0d", ok, p.d.size(),
             p.d[1], drawn);
  end
endmodule
