// In a signed 3-bit type, with values -4 to 3, the bins {-1, [1:10], 15} are
// {-1, [1:3]}.
module test;
  bit signed [2:0] s;
  int cov, tot;

  covergroup cg;
    cp: coverpoint s {
      bins b[] = {-1, [1:10], 15};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    s = -4; c.sample(); show("-4");
    s = -1; c.sample(); show("-1");
    s = 3; c.sample(); show("3");
  end
endmodule
