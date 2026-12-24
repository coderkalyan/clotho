// Tolerance ranges of integral bins: 8 +/- 2 is 6 to 10. 25 percent of 7 is 1.75,
// which is truncated to 1, so 7 +%- 25 is 6 to 8.
module test;
  bit [5:0] a;
  int cov, tot;

  covergroup cg;
    pabs: coverpoint a {
      bins b[] = {[8 +/- 2]};
    }
    prel: coverpoint a {
      bins b[] = {[7 +%- 25]};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 5; c.sample();
    a = 6; c.sample();
    a = 8; c.sample();
    a = 9; c.sample();
    a = 11; c.sample();
    void'(c.pabs.get_inst_coverage(cov, tot));
    $display("absolute: %0d of %0d", cov, tot);
    void'(c.prel.get_inst_coverage(cov, tot));
    $display("relative: %0d of %0d", cov, tot);
  end
endmodule
