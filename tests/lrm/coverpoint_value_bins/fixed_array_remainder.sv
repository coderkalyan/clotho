// Seven values in three bins: two each, and the last bin takes the one left
// over: <0,1>, <2,3>, <4,5,6>.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[3] = {[0:6]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 6; c.sample(); show("6");
    a = 4; c.sample(); show("4");
    a = 1; c.sample(); show("1");
    a = 2; c.sample(); show("2");
  end
endmodule
