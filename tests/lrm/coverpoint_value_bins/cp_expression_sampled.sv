// The coverpoint expression is evaluated when the covergroup is sampled.
module test;
  bit [3:0] a, b;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a ^ b {
      bins six = {6};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    a = 4; b = 2;
    c = new;
    a = 1; b = 0;
    c.sample(); show("a^b is 1");
    a = 5; b = 3;
    show("not sampled");
    c.sample(); show("a^b is 6");
  end
endmodule
