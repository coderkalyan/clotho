// A fixed number of real bins shares out intervals and single values, keeping
// duplicates: <[1.0:2.0),[2.0:3.0)>, <[3.0:4.0],[2.0:3.0)>,
// <[3.0:4.0),[4.0:5.0]>, <1.0,4.0,7.0>.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    cp: coverpoint r {
      bins fixed[4] = {[1.0:4.0], [2.0:5.0], 1.0, 4.0, 7.0};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 2.5; c.sample(); show("2.5");
    r = 7.0; c.sample(); show("7.0");
    r = 4.5; c.sample(); show("4.5");
  end
endmodule
