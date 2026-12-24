// 19.8: stop() and start() on a coverpoint act on that coverpoint of that instance only.
module t;
  int v;
  covergroup cg;
    a: coverpoint v { bins x = {0}; }
    b: coverpoint v { bins y = {0}; }
  endgroup
  cg g1 = new;
  cg g2 = new;
  initial begin
    g1.a.stop();
    g1.sample();
    g2.sample();
    $display("stopped g1.a %0.2f", g1.a.get_inst_coverage());
    $display("other coverpoint g1.b %0.2f", g1.b.get_inst_coverage());
    $display("other instance g2.a %0.2f", g2.a.get_inst_coverage());
    g1.a.start();
    g1.sample();
    $display("started g1.a %0.2f", g1.a.get_inst_coverage());
  end
endmodule
