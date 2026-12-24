// 19.11.1: a coverpoint none of whose bins has a value has coverage 0.0, or 100.0 when
// its weight is 0, and both arguments are set to 0. The weight is option.weight for
// get_inst_coverage() and type_option.weight for get_coverage().
module t;
  int v;
  int c = 9, n = 9;
  covergroup cg;
    p: coverpoint v { bins b = {3}; ignore_bins i = {3}; }
    o: coverpoint v {
      option.weight = 0;
      bins b = {3};
      ignore_bins i = {3};
    }
    z: coverpoint v {
      type_option.weight = 0;
      bins b = {3};
      ignore_bins i = {3};
    }
  endgroup
  cg g = new;
  task show(string s, real r);
    $display("%s %0.2f %0d %0d", s, r, c, n);
    c = 9;
    n = 9;
  endtask
  real r;
  initial begin
    r = g.p.get_inst_coverage(c, n);
    show("weights 1 inst", r);
    r = cg::p::get_coverage(c, n);
    show("weights 1 type", r);
    r = g.o.get_inst_coverage(c, n);
    show("option.weight 0 inst", r);
    r = cg::o::get_coverage(c, n);
    show("option.weight 0 type", r);
    r = g.z.get_inst_coverage(c, n);
    show("type_option.weight 0 inst", r);
    r = cg::z::get_coverage(c, n);
    show("type_option.weight 0 type", r);
  end
endmodule
