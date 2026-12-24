// Table 19-1: a weight shall be an integral value, also in a procedural assignment.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    g.a.option.weight = 2.5;
  end
endmodule
