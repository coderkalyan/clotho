// A guard may follow each form of bins: a list with a with expression, the
// coverpoint's name with one, and a set expression.
module test;
  localparam int V[2] = '{4, 5};
  bit [2:0] a;
  bit g;
  int cov, tot;

  covergroup cg;
    pl: coverpoint a {
      bins b[] = {[0:7]} with (item > 3) iff (g);
    }
    pn: coverpoint a {
      bins b[] = pn with (item > 3) iff (g);
    }
    ps: coverpoint a {
      bins b[] = V iff (g);
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.pl.get_inst_coverage(cov, tot));
    $display("%s: list %0d of %0d", what, cov, tot);
    void'(c.pn.get_inst_coverage(cov, tot));
    $display("%s: name %0d of %0d", what, cov, tot);
    void'(c.ps.get_inst_coverage(cov, tot));
    $display("%s: set %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 5;
    g = 0; c.sample(); show("g=0");
    g = 1; c.sample(); show("g=1");
  end
endmodule
