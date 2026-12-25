// 19.11.3: an automatic bin emptied in one instance is still a bin of the type when
// another instance has it, and the remaining bins keep their names.
module t;
  bit [1:0] a;
  covergroup cg (int ig);
    type_option.merge_instances = 1;
    cp: coverpoint a { ignore_bins i = {ig}; }
  endgroup
  cg g1 = new(0);
  cg g2 = new(1);
  initial begin
    a = 0;
    g1.sample();
    $display("g1 ignores 0: %0.2f", cg::get_coverage());
    a = 1;
    g1.sample();
    $display("g1 samples 1: %0.2f", cg::get_coverage());
    a = 0;
    g2.sample();
    $display("g2 samples 0: %0.2f", cg::get_coverage());
  end
endmodule
