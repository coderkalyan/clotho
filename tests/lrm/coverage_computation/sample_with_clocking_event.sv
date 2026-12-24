// 19.8: sample() can be called at any time, also on a covergroup with a clocking event.
module t;
  bit clk;
  bit [1:0] v;
  covergroup cg @(posedge clk);
    cp: coverpoint v { bins b[] = {[0:3]}; }
  endgroup
  cg g = new;
  initial begin
    v = 1;
    #1 clk = 1;
    #1 $display("event %0.2f", g.get_inst_coverage());
    v = 2;
    g.sample();
    $display("call %0.2f", g.get_inst_coverage());
  end
endmodule
