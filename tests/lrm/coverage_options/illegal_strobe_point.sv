// Table 19-4: strobe is not a type option of a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      type_option.strobe = 1;
    }
  endgroup
  cg g = new;
endmodule
