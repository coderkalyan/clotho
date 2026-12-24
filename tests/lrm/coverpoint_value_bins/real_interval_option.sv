// type_option.real_interval sets the width of the intervals. 0.01, 0.75 to 0.85
// and 0.90 to 0.92 are from the example in 19.5.1, which gives these ranges ten
// bins and two: rounding in the real arithmetic neither adds nor removes a bin.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    ten: coverpoint r {
      type_option.real_interval = 0.01;
      bins b[] = {[0.75:0.85]};
    }
    two: coverpoint r {
      type_option.real_interval = 0.01;
      bins b[] = {[0.90:0.92]};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    r = 0.755; c.sample();
    r = 0.915; c.sample();
    void'(c.ten.get_inst_coverage(cov, tot));
    $display("0.75 to 0.85: %0d of %0d", cov, tot);
    void'(c.two.get_inst_coverage(cov, tot));
    $display("0.90 to 0.92: %0d of %0d", cov, tot);
  end
endmodule
