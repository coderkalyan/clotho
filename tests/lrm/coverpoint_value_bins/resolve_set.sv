// Elements of a set expression that the type cannot express take no part in the
// bins either: 12 is not 4, and -1 is not 7.
module test;
  localparam int V[3] = '{1, 12, -1};
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = V;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 4; c.sample(); show("4");
    a = 7; c.sample(); show("7");
    a = 1; c.sample(); show("1");
  end
endmodule
