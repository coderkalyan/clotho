// 19.11.1, 19.5.5: a bin left without values by ignore_bins is in neither the numerator nor
// the denominator.
module t;
  int v;
  int c, n;
  real r;
  covergroup cg;
    cp: coverpoint v { bins b[] = {[1:4]}; ignore_bins i = {3}; }
  endgroup
  cg g = new;
  initial begin
    v = 1;
    g.sample();
    r = g.cp.get_inst_coverage(c, n);
    $display("%0d of %0d %0.2f", c, n, r);
  end
endmodule
