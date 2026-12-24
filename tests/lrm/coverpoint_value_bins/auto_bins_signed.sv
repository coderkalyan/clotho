// The automatic bins of a signed coverpoint are ranges of its values, starting at
// the lowest: -8 to -4, -3 to 1, and 2 to 7 with the remainder.
module test;
  bit signed [3:0] s;
  int cov, tot;

  covergroup cg;
    cp: coverpoint s {
      option.auto_bin_max = 3;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    s = -3; c.sample(); show("-3");
    s = 1; c.sample(); show("1");
    s = -4; c.sample(); show("-4");
    s = 7; c.sample(); show("7");
  end
endmodule
