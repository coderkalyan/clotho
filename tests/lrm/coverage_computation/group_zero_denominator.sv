// 19.11: when the weights of all items are 0, or all items are excluded, the covergroup's
// coverage is 0.0, or 100.0 when its weight is 0, and both arguments are set to 0,
// whatever its bins hold.
module t;
  int v;
  int c, n;
  real r;
  covergroup cw;
    cp: coverpoint v {
      option.weight = 0;
      type_option.weight = 0;
      bins b = {0};
    }
  endgroup
  covergroup cz;
    option.weight = 0;
    cp: coverpoint v { option.weight = 0; bins b = {0}; }
  endgroup
  covergroup ce;
    cp: coverpoint v { bins b = {3}; ignore_bins i = {3}; }
  endgroup
  cw w = new;
  cz z = new;
  ce e = new;
  initial begin
    w.sample();
    z.sample();
    e.sample();
    c = 9;
    n = 9;
    r = w.get_inst_coverage(c, n);
    $display("item weights 0 inst %0.2f %0d %0d", r, c, n);
    c = 9;
    n = 9;
    r = cw::get_coverage(c, n);
    $display("item weights 0 type %0.2f %0d %0d", r, c, n);
    c = 9;
    n = 9;
    r = z.get_inst_coverage(c, n);
    $display("all weights 0 inst %0.2f %0d %0d", r, c, n);
    $display("items excluded inst %0.2f", e.get_inst_coverage());
    $display("items excluded type %0.2f", ce::get_coverage());
  end
endmodule
