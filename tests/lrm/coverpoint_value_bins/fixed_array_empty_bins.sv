// Three values in five bins: <1>, <4>, <7> and two empty bins, which are left
// out of the coverage.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins fixed[5] = {1, 4, 7};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 1; c.sample(); show("1");
    a = 4; c.sample(); show("4");
    a = 7; c.sample(); show("7");
  end
endmodule
