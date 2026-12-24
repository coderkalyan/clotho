// 19.7, 8.23: option belongs to an instance; only the static type_option is reached
// through the covergroup's name.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    cg::option.weight = 2;
  end
endmodule
