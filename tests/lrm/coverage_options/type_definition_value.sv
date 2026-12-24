// 19.7.1, 8.9: a type option set in the definition is initialized once, like a static
// member: it has the value before there is an instance, and new does not set it again.
module t;
  bit x;
  covergroup cg;
    type_option.weight = 3;
    a: coverpoint x { type_option.comment = "defined"; }
  endgroup
  cg g;
  initial begin
    $display("no instance: group weight=%0d point comment=%s",
             cg::type_option.weight, cg::a::type_option.comment);
    cg::type_option.weight = 7;
    cg::a::type_option.comment = "assigned";
    g = new;
    $display("assigned, then new: group weight=%0d point comment=%s",
             cg::type_option.weight, cg::a::type_option.comment);
  end
endmodule
