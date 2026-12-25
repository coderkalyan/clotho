// The last interval is smaller when the range is not a multiple of the interval:
// [1.0:2.0), [2.0:3.0), [3.0:3.5].
module test;
  real r;
  int cov, tot;

  covergroup cg;
    cp: coverpoint r {
      bins b[] = {[1.0:3.5]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 3.5; c.sample(); show("3.5");
    r = 3.0; c.sample(); show("3.0");
    r = 2.75; c.sample(); show("2.75");
    r = 1.75; c.sample(); show("1.75");
  end
endmodule
