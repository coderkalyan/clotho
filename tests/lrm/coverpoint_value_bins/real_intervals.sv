// An open array divides a real range into intervals 1.0 wide by default:
// [1.0:2.0) and [2.0:3.0]. Only the last includes its high value.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    cp: coverpoint r {
      bins b[] = {[1.0:3.0]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 3.0; c.sample(); show("3.0");
    r = 2.0; c.sample(); show("2.0");
    r = 1.0; c.sample(); show("1.0");
  end
endmodule
