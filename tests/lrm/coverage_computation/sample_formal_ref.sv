// 19.8.1, 13.5.2: a sample() formal may be passed by reference, which is not an output
// direction.
module t;
  int v = 5;
  covergroup cg with function sample (ref int x);
    cp: coverpoint x { bins b = {5}; }
  endgroup
  cg g = new;
  initial begin
    g.sample(v);
    $display("%0.2f", g.cp.get_inst_coverage());
  end
endmodule
