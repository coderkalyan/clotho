// 19.11.2: Bu counts the user-defined cross bins that contribute towards coverage: not one
// whose products are all ignored, nor one that selects no product.
module t;
  int va, vb;
  int c, n;
  real r;
  covergroup cg;
    a: coverpoint va { bins x[] = {[0:1]}; }
    b: coverpoint vb { bins y[] = {[0:1]}; }
    p: cross a, b {
      bins e = binsof(a) intersect {0};
      ignore_bins ig = binsof(a) intersect {0};
    }
    q: cross a, b { bins e = binsof(a) intersect {5}; }
  endgroup
  cg g = new;
  initial begin
    va = 1;
    g.sample();
    r = g.p.get_inst_coverage(c, n);
    $display("only ignored products: %0d of %0d %0.2f", c, n, r);
    r = g.q.get_inst_coverage(c, n);
    $display("no products: %0d of %0d %0.2f", c, n, r);
  end
endmodule
