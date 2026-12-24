// 19.8.1: a name cannot be a formal of both new() and sample().
module t;
  int w;
  covergroup cg
    (int v = 0) with function sample (int v);
    cp: coverpoint w { bins b = {0}; }
  endgroup
  cg g = new;
endmodule
