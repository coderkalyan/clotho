// 19.11.3: bins b[N] overlap where they have the same index, whatever their values.
module t;
  int v;
  covergroup cg (int l, int h);
    type_option.merge_instances = 1;
    cp: coverpoint v { bins b[2] = {[l:h]}; }
  endgroup
  cg g1 = new(0, 3);
  cg g2 = new(4, 7);
  initial begin
    v = 0;
    g1.sample();
    $display("b[0] %0.2f", cg::get_coverage());
    v = 7;
    g2.sample();
    $display("b[1] %0.2f", cg::get_coverage());
  end
endmodule
