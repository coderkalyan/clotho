// 13.4 a): a function shall not contain an expect.
module top;
  bit clk;
  bit a = 1;

  function void f();
    expect (@(posedge clk) a);
  endfunction

  initial $display("done");
endmodule
