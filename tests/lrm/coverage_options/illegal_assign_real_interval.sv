// 19.7.1: real_interval can only be set in the covergroup definition.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    cg::type_option.real_interval = 0.5;
  end
endmodule
