// Integers in the bins of a real coverpoint are converted to real: 2 matches 2.0
// alone, [4:6] is the intervals [4.0:5.0) and [5.0:6.0] and not three values, and
// 5 +/- 0.5 is [4.5:5.5].
module test;
  localparam int TWO = 2;
  real r;
  int cov, tot;

  covergroup cg;
    whole: coverpoint r {
      bins two = {TWO};
      bins b[] = {[4:6]};
    }
    tol: coverpoint r {
      bins b = {[5 +/- 0.5]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.whole.get_inst_coverage(cov, tot));
    $display("%s: whole %0d of %0d", what, cov, tot);
    void'(c.tol.get_inst_coverage(cov, tot));
    $display("%s: tolerance %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 2.25; c.sample(); show("2.25");
    r = 2.0; c.sample(); show("2.0");
    r = 4.25; c.sample(); show("4.25");
    r = 4.5; c.sample(); show("4.5");
    r = 6.0; c.sample(); show("6.0");
  end
endmodule
