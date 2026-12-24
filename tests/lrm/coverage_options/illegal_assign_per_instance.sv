// 19.7: per_instance can only be set in the covergroup definition.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    g.option.per_instance = 1;
  end
endmodule
