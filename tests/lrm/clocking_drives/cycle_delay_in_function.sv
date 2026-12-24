// 13.4: a function shall not contain ##.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  function void f();
    ##1;
  endfunction
endmodule
