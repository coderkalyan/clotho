// 19.7: a value for the same type option more than once is an error.
module t;
  bit x;
  covergroup cg;
    type_option.weight = 2;
    type_option.weight = 3;
    a: coverpoint x;
  endgroup
  cg g = new;
endmodule
