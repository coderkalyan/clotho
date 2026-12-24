// Table 19-1, 19.8: with merge_instances set, get_inst_coverage() returns the instance's
// own coverage and bin counts only where option.get_inst_coverage is set, else those of
// get_coverage(). g1 has bins 0 and 1 and hits both; g2 has 1 and 2 and hits 1. The union
// is three bins, two of them hit.
module t;
  int x;
  covergroup cg(int l, int h, bit track);
    type_option.merge_instances = 1;
    option.get_inst_coverage = track;
    a: coverpoint x { bins b[] = {[l:h]}; }
  endgroup
  cg g1, g2;
  real r;
  int covered, total;
  initial begin
    g1 = new(0, 1, 1);
    g2 = new(1, 2, 0);
    x = 0;
    g1.sample();
    x = 1;
    g1.sample();
    g2.sample();
    r = cg::get_coverage(covered, total);
    $display("type, group: %0.2f, %0d of %0d", r, covered, total);
    r = cg::a::get_coverage(covered, total);
    $display("type, point: %0.2f, %0d of %0d", r, covered, total);
    r = g1.get_inst_coverage(covered, total);
    $display("tracked, group: %0.2f, %0d of %0d", r, covered, total);
    r = g1.a.get_inst_coverage(covered, total);
    $display("tracked, point: %0.2f, %0d of %0d", r, covered, total);
    r = g2.get_inst_coverage(covered, total);
    $display("untracked, group: %0.2f, %0d of %0d", r, covered, total);
    r = g2.a.get_inst_coverage(covered, total);
    $display("untracked, point: %0.2f, %0d of %0d", r, covered, total);
  end
endmodule
