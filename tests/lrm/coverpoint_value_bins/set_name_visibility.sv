// Coverpoint and bin names are not visible in a set expression: vals and more are
// the module's parameters there.
module test;
  localparam int vals[2] = '{1, 3};
  localparam int more[3] = '{5, 6, 7};
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    vals: coverpoint a {
      bins more[] = vals;
      bins other[] = more;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.vals.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 3; c.sample(); show("3");
    a = 6; c.sample(); show("6");
  end
endmodule
