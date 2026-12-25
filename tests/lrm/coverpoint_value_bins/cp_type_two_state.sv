// Assigning the expression to the 2-state type of the coverpoint turns x into 0
// before the value is matched against the bins.
module test;
  logic [3:0] l;
  int cov, tot;

  covergroup cg;
    bit [3:0] cp: coverpoint l {
      bins one = {1};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    l = 4'bx001;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
