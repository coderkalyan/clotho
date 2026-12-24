// A real expression of an int coverpoint is converted as in an assignment,
// which rounds 2.5 to 3.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    int cp: coverpoint r {
      bins two = {2};
      bins three = {3};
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
    r = 3.0; c.sample(); show("3.0");
    r = 2.0; c.sample(); show("2.0");
  end
endmodule
