// 19.7: get_inst_coverage can only be set in the covergroup definition.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    g.option.get_inst_coverage = 1;
  end
endmodule
