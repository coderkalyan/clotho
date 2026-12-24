// Table 19-2, 19.10: cross_retain_auto_bins is not an option of a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      option.cross_retain_auto_bins = 0;
    }
  endgroup
  cg g = new;
endmodule
