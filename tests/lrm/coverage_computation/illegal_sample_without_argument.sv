// 19.3: an overridden sample() replaces the one without arguments, so a formal without a
// default needs an actual.
module t;
  covergroup cg with function sample (int v);
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g = new;
  initial begin
    g.sample(0);
    g.sample();
  end
endmodule
