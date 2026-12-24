// Without a data type, a coverpoint has the self-determined type of its
// expression: a + b is 4 bits wide here, so 15 + 1 is 0.
module test;
  bit [3:0] a, b;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a + b {
      bins zero = {0};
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
