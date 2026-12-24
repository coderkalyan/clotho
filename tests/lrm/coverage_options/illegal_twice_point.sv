// 19.7: a value for the same option of a coverpoint more than once is an error.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      option.weight = 2;
      option.weight = 3;
    }
  endgroup
  cg g = new;
endmodule
