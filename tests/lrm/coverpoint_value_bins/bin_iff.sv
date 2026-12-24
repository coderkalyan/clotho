// A guard on a bin that is false, or x, stops that bin from counting, and no
// other bin.
module test;
  bit [3:0] a;
  logic g;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins guarded = {1} iff (g);
      bins other = {[0:3]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    g = 1;
    c = new;
    a = 1;
    g = 0; c.sample(); show("g=0");
    g = 1'bx; c.sample(); show("g=x");
    g = 1; c.sample(); show("g=1");
  end
endmodule
