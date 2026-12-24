// 19.8, 19.5.2: a transition cannot span a sample taken while stopped, nor start at one.
// Stopping and starting without a sample between them breaks nothing.
module t;
  int v;
  covergroup cg;
    across: coverpoint v { bins b = (1 => 3); }
    hidden: coverpoint v { bins b = (2 => 3); }
  endgroup
  cg g1 = new;
  cg g2 = new;
  cg g3 = new;
  task show(string s, cg g);
    $display("%s: 1=>3 %0.2f 2=>3 %0.2f", s, g.across.get_inst_coverage(),
             g.hidden.get_inst_coverage());
  endtask
  initial begin
    v = 1;
    g1.sample();
    g2.sample();
    g3.sample();
    v = 2;
    g1.across.stop();
    g1.hidden.stop();
    g1.sample();
    g1.across.start();
    g1.hidden.start();
    g2.stop();
    g2.sample();
    g2.start();
    g3.stop();
    g3.start();
    v = 3;
    g1.sample();
    g2.sample();
    g3.sample();
    show("coverpoints stopped at 2", g1);
    show("covergroup stopped at 2", g2);
    show("no sample while stopped", g3);
  end
endmodule
