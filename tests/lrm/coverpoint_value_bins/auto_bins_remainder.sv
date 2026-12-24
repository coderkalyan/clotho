// Eight values in three automatic bins: <0,1>, <2,3>, <4,5,6,7>.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      option.auto_bin_max = 3;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 7; c.sample(); show("7");
    a = 4; c.sample(); show("4");
    a = 2; c.sample(); show("2");
    a = 3; c.sample(); show("3");
    a = 1; c.sample(); show("1");
  end
endmodule
