// 19.7.1: type options may be assigned procedurally at any time, so before there is an
// instance. Creating instances leaves the assigned values alone.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g1, g2;
  task show(string when_);
    $display("%s: group %0d %0d [%s] %0d %0d", when_, cg::type_option.weight,
             cg::type_option.goal, cg::type_option.comment,
             cg::type_option.merge_instances, cg::type_option.distribute_first);
    $display("%s: point %0d %0d [%s]", when_, cg::a::type_option.weight,
             cg::a::type_option.goal, cg::a::type_option.comment);
  endtask
  initial begin
    cg::type_option.weight = 2;
    cg::type_option.goal = 90;
    cg::type_option.comment = "group";
    cg::type_option.merge_instances = 1;
    cg::type_option.distribute_first = 1;
    cg::a::type_option.weight = 3;
    cg::a::type_option.goal = 80;
    cg::a::type_option.comment = "point";
    show("no instance");
    g1 = new;
    show("one instance");
    g2 = new;
    show("two instances");
  end
endmodule
