// 19.11.1: with automatic bins the denominator is the lesser of auto_bin_max and 2**M.
// 19.5.3: for an enum it is the number of constants.
module t;
  typedef enum bit [1:0] {red, green, blue} color_t;
  bit [2:0] v;
  bit [7:0] w;
  color_t color;
  int c, n;
  real r;
  covergroup cg;
    narrow_cp: coverpoint v;
    wide_cp: coverpoint w;
    capped_cp: coverpoint v { option.auto_bin_max = 5; }
    enum_cp: coverpoint color;
  endgroup
  cg g = new;
  initial begin
    g.sample();
    r = g.narrow_cp.get_inst_coverage(c, n);
    $display("3 bits, at most 64: %0d of %0d %0.2f", c, n, r);
    r = g.wide_cp.get_inst_coverage(c, n);
    $display("8 bits, at most 64: %0d of %0d %0.2f", c, n, r);
    r = g.capped_cp.get_inst_coverage(c, n);
    $display("3 bits, at most 5: %0d of %0d %0.2f", c, n, r);
    r = g.enum_cp.get_inst_coverage(c, n);
    $display("3 constants: %0d of %0d %0.2f", c, n, r);
  end
endmodule
