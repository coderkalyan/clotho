// A real coverpoint may have a single default bin, which is not counted.
module test;
  real r;
  int cov, tot;

  covergroup cg;
    cp: coverpoint r {
      bins b = {[0.0:1.0]};
      bins rest = default;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    r = 5.0; c.sample(); show("5.0");
    r = 0.5; c.sample(); show("0.5");
  end
endmodule
