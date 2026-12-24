// 19.11.1, 19.11.3: with merge_instances too, a coverpoint none of whose bins has a value
// has coverage 0.0 and does not contribute to the covergroup's. Without
// option.get_inst_coverage, get_inst_coverage() returns the type's number (Table 19-1),
// so type_option.weight decides that one as well.
module t;
  int v;
  int c, n;
  real r;
  covergroup cg;
    type_option.merge_instances = 1;
    p: coverpoint v { bins b = {3}; ignore_bins i = {3}; }
    q: coverpoint v { bins b = {0}; }
    z: coverpoint v {
      type_option.weight = 0;
      bins b = {3};
      ignore_bins i = {3};
    }
  endgroup
  cg g1 = new;
  cg g2 = new;
  initial begin
    g1.sample();
    c = 9;
    n = 9;
    r = cg::p::get_coverage(c, n);
    $display("p %0.2f %0d %0d", r, c, n);
    $display("cg %0.2f", cg::get_coverage());
    $display("type_option.weight 0 inst %0.2f", g1.z.get_inst_coverage());
  end
endmodule
