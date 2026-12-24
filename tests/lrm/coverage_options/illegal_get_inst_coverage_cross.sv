// Table 19-2: get_inst_coverage is not an option of a cross.
module t;
  bit x, y;
  covergroup cg;
    a: coverpoint x;
    b: coverpoint y;
    c: cross a, b {
      option.get_inst_coverage = 1;
    }
  endgroup
  cg g = new;
endmodule
