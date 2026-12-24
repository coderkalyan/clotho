// 19.8.1, 16.11: an overridden sample() can be called in a property. It is passed the
// property's local variable, and the sampled value of a module variable.
module t;
  bit clk, a, c;
  int b, d;
  covergroup cg with function sample (int v, int w);
    p: coverpoint v { bins first = {2}; }
    q: coverpoint w { bins old = {7}; }
  endgroup
  cg g = new;
  property p1;
    int x;
    @(posedge clk) (a, x = b) ##1 (c, g.sample(x, d));
  endproperty
  cover property (p1);
  initial begin
    a = 1;
    b = 2;
    d = 7;
    #5 clk = 1;
    #5 clk = 0;
    $display("after one clock %0.2f", g.get_inst_coverage());
    a = 0;
    b = 3;
    c = 1;
    #5 clk = 1;
    d = 8;
    #5 $display("local variable %0.2f", g.p.get_inst_coverage());
    $display("module variable %0.2f", g.q.get_inst_coverage());
  end
endmodule
