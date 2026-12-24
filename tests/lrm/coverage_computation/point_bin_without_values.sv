// 19.11.1: a bin left without values by distribution over a fixed number of bins is in
// neither the numerator nor the denominator.
module t;
  int v;
  int c, n;
  real r;
  covergroup cg;
    cp: coverpoint v { bins f[5] = {1, 4, 7}; }
  endgroup
  cg g = new;
  initial begin
    v = 1;
    g.sample();
    r = g.cp.get_inst_coverage(c, n);
    $display("%0d of %0d %0.2f", c, n, r);
  end
endmodule
