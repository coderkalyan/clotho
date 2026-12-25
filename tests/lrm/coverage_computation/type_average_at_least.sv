// 19.11.3: without merge_instances the coverage of each instance is averaged, so each uses
// its own at_least and not the greatest of them.
module t;
  int v;
  int c, n;
  real r;
  covergroup cg (int m);
    option.at_least = m;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g1 = new(1);
  cg g2 = new(3);
  initial begin
    g1.sample();
    g2.sample();
    r = cg::cp::get_coverage(c, n);
    $display("%0d of %0d %0.2f", c, n, r);
  end
endmodule
