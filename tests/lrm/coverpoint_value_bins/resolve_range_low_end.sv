// A range is cut at its low end too: [-3:2] is [0:2] in three unsigned bits.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {[-3:2]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 5; c.sample(); show("5");
    a = 0; c.sample(); show("0");
    a = 2; c.sample(); show("2");
  end
endmodule
