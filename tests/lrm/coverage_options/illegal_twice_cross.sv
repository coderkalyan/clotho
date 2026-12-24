// 19.7: a value for the same option of a cross more than once is an error.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      option.weight = 2;
      option.weight = 3;
    }
  endgroup
  cg g = new;
endmodule
