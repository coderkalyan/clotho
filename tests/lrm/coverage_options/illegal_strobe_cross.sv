// Table 19-4: strobe is not a type option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      type_option.strobe = 1;
    }
  endgroup
  cg g = new;
endmodule
