// 19.11.3, 19.11 a), 19.11.1 a): an instance with nothing to cover is left out of the
// average, not counted as 0. In g2 the bin has the empty range [1:0] (11.4.13).
module t;
  int v;
  covergroup cg (int l, int h);
    cp: coverpoint v { bins b = {[l:h]}; }
  endgroup
  cg g1 = new(0, 0);
  cg g2 = new(1, 0);
  initial begin
    g1.sample();
    $display("coverpoint %0.2f", cg::cp::get_coverage());
    $display("covergroup %0.2f", cg::get_coverage());
  end
endmodule
