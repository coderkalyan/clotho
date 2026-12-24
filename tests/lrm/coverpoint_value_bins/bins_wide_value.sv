// Bins values and samples wider than 64 bits are compared in full: 2**70 + 5 is
// not 5.
module test;
  bit [99:0] a;
  int cov, tot;

  covergroup cg;
    five: coverpoint a {
      bins b = {5};
    }
    wide: coverpoint a {
      bins b = {(100'd1 << 70) + 5};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.five.get_inst_coverage(cov, tot));
    $display("%s: five %0d of %0d", what, cov, tot);
    void'(c.wide.get_inst_coverage(cov, tot));
    $display("%s: wide %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 6; c.sample(); show("6");
    a = (100'd1 << 70) + 5; c.sample(); show("2**70+5");
  end
endmodule
