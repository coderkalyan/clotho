// Table 19-1, 19.10, 6.12.1: a real with an integral value is a legal weight. goal and
// at_least have no such rule, so a real is rounded to their type, int.
module t;
  bit x;
  covergroup cg;
    option.weight = 2.0;
    option.goal = 2.5;
    option.at_least = 2.5;
    a: coverpoint x;
  endgroup
  cg g;
  real r;
  initial begin
    g = new;
    $display("weight from 2.0: %0d", g.option.weight);
    $display("goal from 2.5: %0d", g.option.goal);
    $display("at_least from 2.5: %0d", g.option.at_least);
    r = 3.0;
    g.a.option.weight = r;
    $display("weight assigned from a real variable, 3.0: %0d", g.a.option.weight);
  end
endmodule
