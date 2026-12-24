// A coverpoint name is not visible in another coverpoint's expression or guard:
// there, a and b are the variables.
module test;
  bit [3:0] a, b;
  int cov, tot;

  covergroup cg;
    a: coverpoint b {
      bins two = {2};
    }
    b: coverpoint a iff (a == 1) {
      bins one = {1};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 1; b = 2;
    c.sample();
    void'(c.a.get_inst_coverage(cov, tot));
    $display("a covers b: %0d of %0d", cov, tot);
    void'(c.b.get_inst_coverage(cov, tot));
    $display("b covers a: %0d of %0d", cov, tot);
  end
endmodule
