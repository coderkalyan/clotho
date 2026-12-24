// 14.16: a clockvar is not written through an output argument.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  task set(output bit q);
    q = 1;
  endtask
  initial begin
    set(cb.v);
  end
endmodule
