// 19.7.1: type_option is a static member, one for all instances, whether reached through
// the type or an instance. It is not the instance's option.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g1, g2;
  initial begin
    g1 = new;
    g2 = new;
    g1.type_option.goal = 80;
    g1.a.type_option.goal = 70;
    $display("by type: %0d %0d", cg::type_option.goal, cg::a::type_option.goal);
    $display("by g2: %0d %0d", g2.type_option.goal, g2.a.type_option.goal);
    $display("g1 option: %0d %0d", g1.option.goal, g1.a.option.goal);
  end
endmodule
