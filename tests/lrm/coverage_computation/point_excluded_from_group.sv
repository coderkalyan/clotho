// 19.11.1: a coverpoint none of whose bins has a value does not lower its covergroup's coverage.
module t;
  int v;
  covergroup cg;
    p: coverpoint v { bins b = {3}; ignore_bins i = {3}; }
    q: coverpoint v { bins b = {0}; }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    $display("%0.2f", g.get_inst_coverage());
  end
endmodule
