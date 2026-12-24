// 13.4.4: a drive does not block, so a function may contain one.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  function void set();
    cb.v <= 1;
  endfunction
  initial repeat (4) #5 clk = !clk;
  always @(v) $display("%0d v=%b", $time, v);
  initial begin
    @(cb);
    set();
  end
endmodule
