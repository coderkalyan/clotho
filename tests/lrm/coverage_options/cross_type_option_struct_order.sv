// 19.10: type_option of a cross is a structure with these members in this order. It may be
// assigned as a whole, since each of its members may be assigned (19.7.1).
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b;
  endgroup
  initial begin
    cg::c::type_option = '{6, 7, "cross"};
    $display("cross %0d %0d %s", cg::c::type_option.weight, cg::c::type_option.goal,
             cg::c::type_option.comment);
  end
endmodule
