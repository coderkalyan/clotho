// 19.8: type coverage is over all instances, also those no variable refers to any more,
// which go on sampling on their clocking event.
module t;
  bit clk;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  covergroup cc @(posedge clk);
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g;
  cc k;
  initial begin
    g = new;
    g.sample();
    g = new;
    $display("replaced %0.2f", cg::get_coverage());
    g = null;
    $display("both dropped %0.2f", cg::get_coverage());
    k = new;
    k = null;
    #1 clk = 1;
    #1 $display("event after dropping %0.2f", cc::get_coverage());
  end
endmodule
