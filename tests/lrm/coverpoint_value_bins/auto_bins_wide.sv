// By default at most 64 automatic bins are created: the 2**100 values of a
// 100-bit coverpoint are divided 2**94 to a bin.
module test;
  bit [99:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a;
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = (100'd1 << 94) - 1; c.sample(); show("last of bin 0");
    a = 0; c.sample(); show("first of bin 0");
    a = 100'd1 << 94; c.sample(); show("first of bin 1");
    a = '1; c.sample(); show("last of bin 63");
  end
endmodule
