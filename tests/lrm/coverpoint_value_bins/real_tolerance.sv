// A tolerance around a real value is a range, and is divided like one:
// 8.5 +/- 0.75 is [7.75:8.75) and [8.75:9.25], and 200.0 +%- 0.5, half a percent
// of 200.0, is [199.0:200.0) and [200.0:201.0].
module test;
  real r;
  int cov, tot;

  covergroup cg;
    pabs: coverpoint r {
      bins b[] = {[8.5 +/- 0.75]};
    }
    prel: coverpoint r {
      bins b[] = {[200.0 +%- 0.5]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.pabs.get_inst_coverage(cov, tot));
    $display("%s: absolute %0d of %0d", what, cov, tot);
    void'(c.prel.get_inst_coverage(cov, tot));
    $display("%s: relative %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 7.5; c.sample();
    r = 198.5; c.sample(); show("below");
    r = 7.75; c.sample();
    r = 199.0; c.sample(); show("lowest");
    r = 9.25; c.sample();
    r = 201.0; c.sample(); show("highest");
  end
endmodule
