// Table 19-2: cross_num_print_missing is not an option of a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      option.cross_num_print_missing = 1;
    }
  endgroup
  cg g = new;
endmodule
