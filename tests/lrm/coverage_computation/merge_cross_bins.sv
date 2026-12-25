// 19.11.3: automatic cross bins overlap where the names of the crossed bins are the same.
// 19.7.1, 19.11: the covergroup's coverage is the average of its merged items (33.33, 100
// and 33.33), not the ratio of all their bins, which the two arguments count.
module t;
  int va, vb;
  int c, n;
  real r;
  covergroup cg (int l, int h);
    type_option.merge_instances = 1;
    a: coverpoint va { bins x[] = {[l:h]}; }
    b: coverpoint vb { bins y = {0}; }
    ab: cross a, b;
  endgroup
  cg g1 = new(0, 1);
  cg g2 = new(1, 2);
  initial begin
    va = 1;
    g1.sample();
    g2.sample();
    $display("<x[1],y> in both %0.2f", cg::ab::get_coverage());
    r = cg::get_coverage(c, n);
    $display("covergroup %0d of %0d %0.2f", c, n, r);
  end
endmodule
