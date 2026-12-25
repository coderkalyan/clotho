// 19.7: a covergroup option is a default for all coverpoints, also those written before
// it, and does not replace what a coverpoint sets for itself.
module t;
  bit [3:0] v;
  covergroup cg;
    a: coverpoint v;
    b: coverpoint v { option.auto_bin_max = 8; }
    option.auto_bin_max = 2;
  endgroup
  cg g;
  real r;
  int covered, total;
  initial begin
    g = new;
    r = g.a.get_inst_coverage(covered, total);
    $display("inherited: %0d bins", total);
    r = g.b.get_inst_coverage(covered, total);
    $display("own: %0d bins", total);
  end
endmodule
