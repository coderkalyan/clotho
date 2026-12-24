// Table 19-2: get_inst_coverage is not an option of a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      option.get_inst_coverage = 1;
    }
  endgroup
  cg g = new;
endmodule
