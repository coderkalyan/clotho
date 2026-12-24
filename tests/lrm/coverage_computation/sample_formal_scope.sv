// 19.8.1: the formals of an overridden sample() are searched before the enclosing scope.
module t;
  int x = 1;
  covergroup cg with function sample (int x);
    cp: coverpoint x { bins formal = {2}; }
  endgroup
  cg g = new;
  initial begin
    g.sample(2);
    $display("%0.2f", g.cp.get_inst_coverage());
  end
endmodule
