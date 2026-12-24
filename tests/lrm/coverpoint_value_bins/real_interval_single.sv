// A range no wider than the interval has one bin, which includes both bounds.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    cp: coverpoint r {
      bins narrower[] = {[0.25:0.75]};
      bins equal[] = {[5.0:6.0]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 0.75; c.sample(); show("0.75");
    r = 6.0; c.sample(); show("6.0");
    r = 5.0; c.sample(); show("5.0");
  end
endmodule
