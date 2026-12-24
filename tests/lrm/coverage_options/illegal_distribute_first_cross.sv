// Table 19-4: distribute_first is not a type option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      type_option.distribute_first = 1;
    }
  endgroup
  cg g = new;
endmodule
