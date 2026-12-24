// Table 19-4: distribute_first is not a type option of a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      type_option.distribute_first = 1;
    }
  endgroup
  cg g = new;
endmodule
