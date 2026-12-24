// With distribute_first, the values are distributed as <0,1,2,3>, <4,5,6,7>
// before the with expression is applied. It empties the first bin, which is then
// left out of the coverage.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    type_option.distribute_first = 1;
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
    a = 3; c.sample(); show("3");
    a = 4; c.sample(); show("4");
    a = 7; c.sample(); show("7");
  end
endmodule
