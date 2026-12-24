// With a data type, the value is what a variable of that type would hold after
// being assigned the expression: a + b is evaluated in 8 bits, so 15 + 1 is 16.
module test;
  bit [3:0] a, b;
  int cov, tot;

  covergroup cg;
    bit [7:0] cp: coverpoint a + b {
      bins sixteen = {16};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 15; b = 1;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
