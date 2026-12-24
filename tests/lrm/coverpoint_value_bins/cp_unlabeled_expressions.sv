// Coverpoints of expressions need no label, and two of them do not clash. They
// have no name to use, so the covergroup's bins are counted.
module test;
  bit [3:0] a, b;
  int cov, tot;

  covergroup cg;
    coverpoint a + b {
      bins s = {3};
    }
    coverpoint a - b {
      bins d = {1};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 2; b = 1;
    c.sample();
    void'(c.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
