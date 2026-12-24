// 19.7: cross_retain_auto_bins can only be set in a definition.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    g.option.cross_retain_auto_bins = 0;
  end
endmodule
