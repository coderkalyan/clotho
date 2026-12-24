// A real range with $ is one bin, never divided into intervals. In the fixed
// array two of the four bins are empty.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    open: coverpoint r {
      bins a[] = {3.0, [0.75:$], [$:-1.0]};
    }
    fixed: coverpoint r {
      bins a[4] = {3.0, [0.75:$]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.open.get_inst_coverage(cov, tot));
    $display("%s: open %0d of %0d", what, cov, tot);
    void'(c.fixed.get_inst_coverage(cov, tot));
    $display("%s: fixed %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 0.5; c.sample(); show("0.5");
    r = 1000.5; c.sample(); show("1000.5");
    r = 3.0; c.sample(); show("3.0");
    r = -1000.5; c.sample(); show("-1000.5");
  end
endmodule
