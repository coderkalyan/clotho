// 19.8 (Table 19-5): sample() cannot be called on a coverpoint.
module t;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    g.cp.sample();
  end
endmodule
