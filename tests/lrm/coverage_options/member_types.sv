// 19.10: the number options are int, signed and 2-state; the switches are one bit.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  logic [31:0] v;
  int two;
  initial begin
    g = new;
    g.option.goal = -5;
    $display("negative goal: %0d, below zero: %0d", g.option.goal, g.option.goal < 0);
    v = 32'b1x1;
    g.a.option.goal = v;
    $display("goal from 1x1: %b", g.a.option.goal);
    two = 2;
    cg::type_option.merge_instances = two;
    $display("switch from 2: %0d", cg::type_option.merge_instances);
  end
endmodule
