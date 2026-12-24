// Table 19-4: real_interval is not a type option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      type_option.real_interval = 0.5;
    }
  endgroup
  cg g = new;
endmodule
