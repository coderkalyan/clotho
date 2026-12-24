// In an open array, each real value listed on its own has its own bin, which
// matches exactly that value. A value listed twice still has one bin.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    distinct: coverpoint r {
      bins b[] = {[1.0:2.0], 7.5, 9.0};
    }
    repeated: coverpoint r {
      bins b[] = {7.5, 7.5, 9.0};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.distinct.get_inst_coverage(cov, tot));
    $display("%s: distinct %0d of %0d", what, cov, tot);
    void'(c.repeated.get_inst_coverage(cov, tot));
    $display("%s: repeated %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 7.75; c.sample(); show("7.75");
    r = 7.5; c.sample(); show("7.5");
    r = 9.0; c.sample(); show("9.0");
    r = 1.5; c.sample(); show("1.5");
  end
endmodule
