// Table 19-1: a weight shall be an integral value; 2.5 is not rounded to one.
module t;
  bit x;
  covergroup cg;
    option.weight = 2.5;
    a: coverpoint x;
  endgroup
  cg g = new;
endmodule
