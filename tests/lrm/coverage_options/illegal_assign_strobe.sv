// 19.7.1: strobe can only be set in the covergroup definition.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    cg::type_option.strobe = 1;
  end
endmodule
