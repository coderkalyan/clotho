// A range of a signed coverpoint is cut at the lowest negative value: [-10:-3] is
// [-4:-3] in three bits.
module test;
  bit signed [2:0] s;
  int cov, tot;

  covergroup cg;
    cp: coverpoint s {
      bins b[] = {[-10:-3]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    s = -2; c.sample(); show("-2");
    s = -4; c.sample(); show("-4");
    s = -3; c.sample(); show("-3");
  end
endmodule
