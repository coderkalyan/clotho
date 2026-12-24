// Table 19-1: a weight shall be non-negative.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      option.weight = -1;
    }
  endgroup
  cg g = new;
endmodule
