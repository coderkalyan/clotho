// Table 19-3: the default of each type option of a covergroup and a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    $display("group weight=%0d", cg::type_option.weight);
    $display("group goal=%0d", cg::type_option.goal);
    $display("group comment=[%s]", cg::type_option.comment);
    $display("group strobe=%0d", cg::type_option.strobe);
    $display("group merge_instances=%0d", cg::type_option.merge_instances);
    $display("group distribute_first=%0d", cg::type_option.distribute_first);
    $display("group real_interval=%0.2f", cg::type_option.real_interval);
    $display("point weight=%0d", cg::a::type_option.weight);
    $display("point goal=%0d", cg::a::type_option.goal);
    $display("point comment=[%s]", cg::a::type_option.comment);
    $display("point real_interval=%0.2f", cg::a::type_option.real_interval);
  end
endmodule
