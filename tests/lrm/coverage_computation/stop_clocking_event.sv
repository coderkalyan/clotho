// 19.8, 19.3: a covergroup samples on its clocking event as if the process triggering the
// event called sample(), so what counts is whether it is stopped at that instant.
module t;
  bit clk;
  int v;
  covergroup cg @(posedge clk);
    cp: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  cg g = new;
  initial begin
    #1 v = 0;
    g.stop();
    clk = 1;
    g.start();
    #1 $display("started after the event %0.2f", g.get_inst_coverage());
    clk = 0;
    #1 v = 1;
    clk = 1;
    g.stop();
    #1 $display("stopped after the event %0.2f", g.get_inst_coverage());
  end
endmodule
