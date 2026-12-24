// In a range of a signed coverpoint, $ is the lowest negative or the highest
// positive value: -8 or 7 in four bits.
module test;
  bit signed [3:0] s;
  int cov, tot;

  covergroup cg;
    cp: coverpoint s {
      bins lower[] = {[$:-6]};
      bins upper[] = {[6:$]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    s = -8; c.sample(); show("-8");
    s = 7; c.sample(); show("7");
  end
endmodule
