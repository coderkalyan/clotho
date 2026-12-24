// By default the with expression is applied before the values are distributed:
// 4 to 7 remain, giving <4,5>, <6,7>.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[2] = {[0:7]} with (item >= 4);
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
    a = 5; c.sample(); show("5");
    a = 6; c.sample(); show("6");
  end
endmodule
