// 13.4 a): a function shall not contain a cycle delay.
module top;
  bit clk;
  default clocking cb @(posedge clk);
  endclocking

  function void f();
    ##1;
  endfunction

  initial $display("done");
endmodule
