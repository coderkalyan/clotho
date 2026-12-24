// Table 19-4: merge_instances is not a type option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      type_option.merge_instances = 1;
    }
  endgroup
  cg g = new;
endmodule
