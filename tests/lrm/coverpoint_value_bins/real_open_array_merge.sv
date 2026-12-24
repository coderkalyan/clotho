// In an open array, identical intervals of several ranges share a bin, while
// intervals that differ only in whether the high value is included do not. The
// bins are [1.0:2.0), [2.0:3.0) from two ranges, [3.0:4.0], [3.0:4.0),
// [4.0:5.0], 3.25 and [1.0:2.0].
module test;
  real r;
  int cov, tot;

  covergroup cg;
    cp: coverpoint r {
      bins b[] = {[1.0:4.0], [2.0:5.0], 3.25, [1.5 +/- 0.5]};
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
    r = 4.0; c.sample(); show("4.0");
    r = 3.5; c.sample(); show("3.5");
    r = 2.0; c.sample(); show("2.0");
    r = 1.0; c.sample(); show("1.0");
    r = 3.25; c.sample(); show("3.25");
  end
endmodule
