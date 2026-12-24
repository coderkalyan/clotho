// Table 19-3: a weight shall be non-negative.
module t;
  bit x;
  covergroup cg;
    type_option.weight = -1;
    a: coverpoint x;
  endgroup
  cg g = new;
endmodule
