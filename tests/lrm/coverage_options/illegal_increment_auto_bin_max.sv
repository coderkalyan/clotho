// 19.7: auto_bin_max can only be set in a definition, so it may not be incremented either.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    g.a.option.auto_bin_max++;
  end
endmodule
