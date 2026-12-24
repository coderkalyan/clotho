// Table 19-2: name is not an option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      option.name = "c";
    }
  endgroup
  cg g = new;
endmodule
