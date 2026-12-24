// 13.4 a): a function shall not contain a delay control.
module top;
  function void f();
    #1;
  endfunction

  initial $display("done");
endmodule
