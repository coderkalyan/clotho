// 19.7: auto_bin_max can only be set in the covergroup or coverpoint definition.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    g.a.option.auto_bin_max = 4;
  end
endmodule
