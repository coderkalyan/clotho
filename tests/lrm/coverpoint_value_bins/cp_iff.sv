// A false guard, evaluated at the sampling point, disables its own coverpoint
// and no other. Zero and x are false, and any known nonzero value is true.
module test;
  bit [3:0] a;
  logic [1:0] g;
  int cov, tot;

  covergroup cg;
    guarded: coverpoint a iff (g) {
      bins one = {1};
    }
    other: coverpoint a {
      bins one = {1};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.guarded.get_inst_coverage(cov, tot));
    $display("%s: guarded %0d of %0d", what, cov, tot);
    void'(c.other.get_inst_coverage(cov, tot));
    $display("%s: other %0d of %0d", what, cov, tot);
  endtask

  initial begin
    g = 1;
    c = new;
    a = 1;
    g = 0; c.sample(); show("g=0");
    g = 'x; c.sample(); show("g=x");
    g = 2; c.sample(); show("g=2");
  end
endmodule
