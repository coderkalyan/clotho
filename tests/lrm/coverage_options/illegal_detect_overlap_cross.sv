// Table 19-2: detect_overlap is not an option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      option.detect_overlap = 1;
    }
  endgroup
  cg g = new;
endmodule
