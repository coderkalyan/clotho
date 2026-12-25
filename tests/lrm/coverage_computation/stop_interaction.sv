// 19.8, 19.6.1: a stopped coverpoint matches no bin, so its crosses do not count. An item
// collects only while both it and its covergroup are started; stop() and start() on one do
// not change the other.
module t;
  int va, vb;
  covergroup cg;
    a: coverpoint va { bins x[] = {[0:1]}; }
    b: coverpoint vb { bins y = {0}; }
    ab: cross a, b;
  endgroup
  cg g1 = new;
  cg g2 = new;
  cg g3 = new;
  initial begin
    g1.a.stop();
    g1.sample();
    $display("coverpoint stopped: cross %0.2f", g1.ab.get_inst_coverage());
    g1.a.start();
    g1.sample();
    $display("coverpoint started: cross %0.2f", g1.ab.get_inst_coverage());

    g2.a.stop();
    g2.stop();
    g2.start();
    g2.sample();
    $display("covergroup restarted: stopped a %0.2f b %0.2f", g2.a.get_inst_coverage(),
             g2.b.get_inst_coverage());

    g3.stop();
    g3.a.start();
    g3.sample();
    $display("covergroup stopped: started a %0.2f", g3.a.get_inst_coverage());
  end
endmodule
