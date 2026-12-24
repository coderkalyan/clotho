// Before with, the coverpoint's own name stands for all values of its type. The
// name may come from the variable (a) or from a label (ps).
module test;
  bit [3:0] a;
  bit signed [3:0] s;
  int cov, tot;

  covergroup cg;
    coverpoint a {
      bins mod4[] = a with (item % 4 == 0);
    }
    ps: coverpoint s {
      bins neg[] = ps with (item < -5);
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 12; s = -8; c.sample();
    a = 13; s = 6; c.sample();
    void'(c.a.get_inst_coverage(cov, tot));
    $display("a: %0d of %0d", cov, tot);
    void'(c.ps.get_inst_coverage(cov, tot));
    $display("ps: %0d of %0d", cov, tot);
  end
endmodule
