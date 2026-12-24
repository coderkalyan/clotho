// 19.11: a covergroup with no items has coverage 0.0, or 100.0 when its weight is 0:
// option.weight for get_inst_coverage(), type_option.weight for get_coverage().
module t;
  int c = 9, n = 9;
  covergroup cg;
  endgroup
  covergroup co;
    option.weight = 0;
  endgroup
  covergroup cz;
    type_option.weight = 0;
  endgroup
  cg g = new;
  co o = new;
  cz z = new;
  task show(string s, real r);
    $display("%s %0.2f %0d %0d", s, r, c, n);
    c = 9;
    n = 9;
  endtask
  real r;
  initial begin
    r = g.get_inst_coverage(c, n);
    show("weights 1 inst", r);
    r = cg::get_coverage(c, n);
    show("weights 1 type", r);
    r = o.get_inst_coverage(c, n);
    show("option.weight 0 inst", r);
    r = co::get_coverage(c, n);
    show("option.weight 0 type", r);
    r = z.get_inst_coverage(c, n);
    show("type_option.weight 0 inst", r);
    r = cz::get_coverage(c, n);
    show("type_option.weight 0 type", r);
  end
endmodule
