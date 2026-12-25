// Table 19-4: merge_instances is not a type option of a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      type_option.merge_instances = 1;
    }
  endgroup
  cg g = new;
endmodule
