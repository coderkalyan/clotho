// 19.11.1: a coverpoint's coverage is its covered bins over its bins, not values or hits.
module t;
  int v;
  int c, n;
  real r;
  covergroup cg;
    cp: coverpoint v {
      bins lo = {[0:9]};
      bins mid = {10, 11};
      bins hi[2] = {[12:15]};
    }
  endgroup
  cg g = new;
  initial begin
    v = 0;
    g.sample();
    g.sample();
    v = 1;
    g.sample();
    v = 12;
    g.sample();
    r = g.cp.get_inst_coverage(c, n);
    $display("%0d of %0d %0.2f", c, n, r);
  end
endmodule
