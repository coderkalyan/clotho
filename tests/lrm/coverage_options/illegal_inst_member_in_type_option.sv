// 19.10: at_least is a member of option, not of type_option.
module t;
  bit x;
  covergroup cg;
    type_option.at_least = 2;
    a: coverpoint x;
  endgroup
  cg g = new;
endmodule
