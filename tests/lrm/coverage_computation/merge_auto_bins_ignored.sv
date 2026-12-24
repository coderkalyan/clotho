// 19.11.3: an ignored value does not change the name of an automatic bin, so the bins of
// instances that ignore different values still overlap.
module t;
  bit [3:0] a;
  covergroup cg (int ig);
    type_option.merge_instances = 1;
    option.auto_bin_max = 4;
    cp: coverpoint a { ignore_bins i = {ig}; }
  endgroup
  cg g1 = new(3);
  cg g2 = new(2);
  initial begin
    a = 0;
    g1.sample();
    $display("%0.2f", cg::get_coverage());
    a = 1;
    g2.sample();
    $display("%0.2f", cg::get_coverage());
  end
endmodule
