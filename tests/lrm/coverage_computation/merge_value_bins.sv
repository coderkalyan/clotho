// 19.11.3: with merge_instances, type coverage and its two counts are those of the union of
// the instances' bins; bins b[] overlap where they have the same value. The instances'
// option.weight has no part in it.
module t;
  int a;
  int c, n;
  real r;
  covergroup gt (int l, int h, int w);
    type_option.merge_instances = 1;
    option.get_inst_coverage = 1;
    option.weight = w;
    cp: coverpoint a { bins b[] = {[l:h]}; }
  endgroup
  gt gv1 = new(0, 1, 0);
  gt gv2 = new(1, 2, 3);
  initial begin
    a = 0;
    gv1.sample();
    a = 1;
    gv1.sample();
    gv2.sample();
    r = gt::get_coverage(c, n);
    $display("gt %0d of %0d %0.2f", c, n, r);
    r = gt::cp::get_coverage(c, n);
    $display("cp %0d of %0d %0.2f", c, n, r);
    $display("gv1 %0.2f gv2 %0.2f", gv1.get_inst_coverage(), gv2.get_inst_coverage());
  end
endmodule
