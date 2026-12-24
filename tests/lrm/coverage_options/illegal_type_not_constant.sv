// 19.7.1: a type option takes a constant expression, which a covergroup argument is not.
module t;
  bit x;
  covergroup cg(int w);
    a: coverpoint x {
      option.weight = w;
      type_option.weight = w;
    }
  endgroup
  cg g = new(2);
endmodule
