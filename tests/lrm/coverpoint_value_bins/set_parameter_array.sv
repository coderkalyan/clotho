// The values of a bin may be given by an expression that is an array.
module test;
  localparam int V[3] = '{1, 4, 9};
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins any = V;
      bins each[] = V;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 2; c.sample(); show("2");
    a = 9; c.sample(); show("9");
    a = 4; c.sample(); show("4");
  end
endmodule
