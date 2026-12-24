// 19.7: a value for the same option more than once is an error, also the same value and
// with something between.
module t;
  bit x;
  covergroup cg;
    option.at_least = 2;
    a: coverpoint x;
    option.at_least = 2;
  endgroup
  cg g = new;
endmodule
