// Table 19-2: auto_bin_max is not an option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      option.auto_bin_max = 4;
    }
  endgroup
  cg g = new;
endmodule
