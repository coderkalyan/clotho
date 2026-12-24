// 19.7, 19.11.1: the coverage of a coverpoint without values depends on the option.weight
// its instance has when it is queried. The range [1:0] is empty (11.4.13).
module t;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b = {[1:0]}; }
  endgroup
  cg g1 = new;
  cg g2 = new;
  initial begin
    g1.cp.option.weight = 0;
    $display("g1 set to 0: %0.2f", g1.cp.get_inst_coverage());
    $display("g2 not set: %0.2f", g2.cp.get_inst_coverage());
    g1.cp.option.weight = 1;
    $display("g1 set to 1: %0.2f", g1.cp.get_inst_coverage());
  end
endmodule
