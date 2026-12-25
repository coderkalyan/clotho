// 19.8.1: a covergroup may have both argument lists; the formals of new() set options and bins.
module t;
  covergroup cg (int lim, int w) with function sample (input int v, input bit b);
    option.weight = w;
    p: coverpoint v { bins hit = {lim}; }
    q: coverpoint b { bins hit = {1}; }
  endgroup
  cg g = new(3, 2);
  initial begin
    g.sample(3, 0);
    $display("weight %0d", g.option.weight);
    $display("p %0.2f q %0.2f", g.p.get_inst_coverage(), g.q.get_inst_coverage());
  end
endmodule
