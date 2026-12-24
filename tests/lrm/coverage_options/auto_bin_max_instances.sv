// 19.7: auto_bin_max is given per instance, is a default for coverpoints, and can be
// set back to 64 by a coverpoint.
module t;
  bit [7:0] v;
  covergroup cg(int n);
    option.auto_bin_max = n;
    a: coverpoint v;
    b: coverpoint v { option.auto_bin_max = 64; }
  endgroup
  cg g1, g2;
  real r;
  int covered, total;
  initial begin
    g1 = new(2);
    g2 = new(4);
    r = g1.a.get_inst_coverage(covered, total);
    $display("g1 inherited: %0d bins", total);
    r = g1.b.get_inst_coverage(covered, total);
    $display("g1 own: %0d bins", total);
    r = g2.a.get_inst_coverage(covered, total);
    $display("g2 inherited: %0d bins", total);
    r = g2.b.get_inst_coverage(covered, total);
    $display("g2 own: %0d bins", total);
  end
endmodule
