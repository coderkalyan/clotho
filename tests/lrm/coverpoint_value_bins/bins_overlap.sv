// A value in two bins counts in both.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins lower = {[0:5]};
      bins upper = {[3:8]};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 4;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
