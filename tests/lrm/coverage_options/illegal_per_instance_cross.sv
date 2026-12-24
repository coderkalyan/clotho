// Table 19-2: per_instance is not an option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      option.per_instance = 1;
    }
  endgroup
  cg g = new;
endmodule
