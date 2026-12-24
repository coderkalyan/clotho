// A default bin is a defined bin, so no automatic bins are created next to it,
// and nothing is left to count.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins rest = default;
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 7;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
