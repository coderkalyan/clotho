// 19.10: type_option of a covergroup and a coverpoint is a structure with these members in
// this order.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  var type(cg::type_option) s;
  var type(cg::a::type_option) p;
  initial begin
    s = '{2, 3, "group", 1'b0, 1'b1, 1'b0, 0.25};
    $display("group %0d %0d %s %b%b%b %0.2f", s.weight, s.goal, s.comment,
             s.strobe, s.merge_instances, s.distribute_first, s.real_interval);
    p = '{4, 5, "point", 0.5};
    $display("point %0d %0d %s %0.2f", p.weight, p.goal, p.comment, p.real_interval);
  end
endmodule
