// 19.8: stop() and start() on a cross act on the cross of that instance, not on its
// coverpoints.
module t;
  int va, vb;
  covergroup cg;
    a: coverpoint va { bins x[] = {[0:1]}; }
    b: coverpoint vb { bins y[] = {[0:1]}; }
    ab: cross a, b;
  endgroup
  cg g1 = new;
  cg g2 = new;
  initial begin
    g1.sample();
    g1.ab.stop();
    va = 1;
    vb = 1;
    g1.sample();
    g2.sample();
    $display("stopped g1.ab %0.2f", g1.ab.get_inst_coverage());
    $display("coverpoints g1.a %0.2f g1.b %0.2f", g1.a.get_inst_coverage(),
             g1.b.get_inst_coverage());
    $display("other instance g2.ab %0.2f", g2.ab.get_inst_coverage());
    g1.ab.start();
    g1.sample();
    $display("started g1.ab %0.2f", g1.ab.get_inst_coverage());
  end
endmodule
