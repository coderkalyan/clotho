// 19.8: get_coverage() is the type coverage through :: and through any instance, over all
// instances there are when it is called; get_inst_coverage() is that of the instance.
module t;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b = {1}; }
  endgroup
  cg g1 = new;
  cg g2;
  initial begin
    v = 1;
    g1.sample();
    $display("one instance %0.2f", cg::get_coverage());
    g2 = new;
    $display("cg:: %0.2f", cg::get_coverage());
    $display("cg::cp:: %0.2f", cg::cp::get_coverage());
    $display("g1. %0.2f", g1.get_coverage());
    $display("g2. %0.2f", g2.get_coverage());
    $display("g1.cp. %0.2f", g1.cp.get_coverage());
    $display("g2.cp. %0.2f", g2.cp.get_coverage());
    $display("inst g1 %0.2f g1.cp %0.2f", g1.get_inst_coverage(), g1.cp.get_inst_coverage());
    $display("inst g2 %0.2f g2.cp %0.2f", g2.get_inst_coverage(), g2.cp.get_inst_coverage());
  end
endmodule
