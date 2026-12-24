// 19.8: stop() stops one instance and start() resumes it; neither discards what was
// collected, nor affects another instance.
module t;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b[] = {[0:3]}; }
  endgroup
  cg g1 = new;
  cg g2 = new;
  task show(string s);
    $display("%s g1 %0.2f g2 %0.2f", s, g1.get_inst_coverage(), g2.get_inst_coverage());
  endtask
  initial begin
    v = 0;
    g1.sample();
    g2.sample();
    show("collecting");
    g1.stop();
    v = 1;
    g1.sample();
    g2.sample();
    show("stopped");
    g1.start();
    show("started");
    v = 2;
    g1.sample();
    g2.sample();
    show("collecting");
  end
endmodule
