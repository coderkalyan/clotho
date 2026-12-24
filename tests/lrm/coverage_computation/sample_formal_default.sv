// 19.3, 13.5.4: a sample() formal with a default may be left out of the call, and actuals
// may be bound by name.
module t;
  covergroup cg with function sample (int v = 3, int w);
    p: coverpoint v { bins b = {3}; }
    q: coverpoint w { bins b = {7}; }
  endgroup
  cg g = new;
  initial begin
    g.sample(.w(7));
    $display("p %0.2f q %0.2f", g.p.get_inst_coverage(), g.q.get_inst_coverage());
  end
endmodule
