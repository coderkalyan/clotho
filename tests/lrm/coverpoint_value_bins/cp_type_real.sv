// A coverpoint declared real has real bins even if its expression is integral:
// the bounds 0.5 and 1.5 are not rounded.
module test;
  int i;
  int cov, tot;

  covergroup cg;
    real cp: coverpoint i {
      bins near_one = {[0.5:1.5]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    i = 0; c.sample(); show("0");
    i = 2; c.sample(); show("2");
    i = 1; c.sample(); show("1");
  end
endmodule
