// Table 19-4: each type option set in the definition of a covergroup and a coverpoint,
// beside instance options of the same name. The covergroup's are not defaults for b,
// which sets none. real_interval_levels has the coverpoint's real_interval.
module t;
  bit x, y;
  covergroup cg;
    option.weight = 12;
    type_option.weight = 2;
    type_option.goal = 90;
    type_option.comment = "group";
    type_option.strobe = 1;
    type_option.merge_instances = 1;
    type_option.distribute_first = 1;
    type_option.real_interval = 0.5;
    a: coverpoint x {
      option.weight = 13;
      type_option.weight = 3;
      type_option.goal = 80;
      type_option.comment = "point";
    }
    b: coverpoint y;
  endgroup
  cg g;
  initial begin
    g = new;
    $display("group weight=%0d", cg::type_option.weight);
    $display("group goal=%0d", cg::type_option.goal);
    $display("group comment=%s", cg::type_option.comment);
    $display("group strobe=%0d", cg::type_option.strobe);
    $display("group merge_instances=%0d", cg::type_option.merge_instances);
    $display("group distribute_first=%0d", cg::type_option.distribute_first);
    $display("group real_interval=%0.2f", cg::type_option.real_interval);
    $display("point weight=%0d", cg::a::type_option.weight);
    $display("point goal=%0d", cg::a::type_option.goal);
    $display("point comment=%s", cg::a::type_option.comment);
    $display("instance weights %0d %0d", g.option.weight, g.a.option.weight);
    $display("unset point weight=%0d", cg::b::type_option.weight);
    $display("unset point goal=%0d", cg::b::type_option.goal);
    $display("unset point comment=[%s]", cg::b::type_option.comment);
  end
endmodule
