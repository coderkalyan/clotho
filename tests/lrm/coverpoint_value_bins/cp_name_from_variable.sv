// A coverpoint of a single variable takes the variable's name if it has no
// label. A labeled one takes its label, even when the variable is the same.
module test;
  bit [3:0] a, b;
  int cov, tot;

  covergroup cg (ref bit [3:0] x, ref bit [3:0] y);
    coverpoint x;
    lab: coverpoint y;
    cx: coverpoint x {
      bins nine = {9};
    }
  endgroup

  cg c;

  initial begin
    c = new(a, b);
    a = 1; b = 2; c.sample();
    a = 9; b = 2; c.sample();
    void'(c.x.get_inst_coverage(cov, tot));
    $display("x: %0d of %0d", cov, tot);
    void'(c.lab.get_inst_coverage(cov, tot));
    $display("lab: %0d of %0d", cov, tot);
    void'(c.cx.get_inst_coverage(cov, tot));
    $display("cx: %0d of %0d", cov, tot);
  end
endmodule
