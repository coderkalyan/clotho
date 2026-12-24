// Duplicates are kept when values are distributed over a fixed number of bins:
// <1,2,3>, <4,5,6>, <7,8,9>, <10,1,4,7>.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins fixed[4] = {[1:10], 1, 4, 7};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 1; c.sample(); show("1");
    a = 10; c.sample(); show("10");
    a = 4; c.sample(); show("4");
    a = 9; c.sample(); show("9");
  end
endmodule
