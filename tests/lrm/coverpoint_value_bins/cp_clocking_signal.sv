// A coverpoint of a clocking block signal samples the value the clocking block
// made available (#1step before the edge), not the signal's present value.
module test;
  bit clk;
  bit [3:0] a;
  int cov, tot;

  clocking cb @(posedge clk);
    input a;
  endclocking

  covergroup cg;
    cp: coverpoint cb.a {
      bins at_edge = {1};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    a = 1;
    #5 clk = 1;
    #1 a = 2;
    #1 c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
