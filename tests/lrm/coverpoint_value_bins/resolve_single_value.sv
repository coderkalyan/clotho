// A single value that the coverpoint's type cannot express takes no part in the
// bins. In three unsigned bits -1 does not become 7, 12 does not become 4, and
// 2.5 becomes neither 3 nor 2.
module test;
  bit [2:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {1, -1, 12, 2.5};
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
    a = 3; c.sample(); show("3");
    a = 2; c.sample(); show("2");
    a = 1; c.sample(); show("1");
  end
endmodule
