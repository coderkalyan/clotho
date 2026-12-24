// 19.11: crosses are items of the covergroup as coverpoints are, each with its own
// option.weight.
module t;
  int va, vb;
  covergroup cg;
    a: coverpoint va { option.weight = 3; bins x[] = {[0:1]}; }
    b: coverpoint vb { option.weight = 1; bins y[] = {[0:1]}; }
    ab: cross a, b { option.weight = 4; }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    va = 1;
    g.sample();
    $display("a %0.2f b %0.2f ab %0.2f", g.a.get_inst_coverage(),
             g.b.get_inst_coverage(), g.ab.get_inst_coverage());
    $display("inst %0.2f", g.get_inst_coverage());
  end
endmodule
