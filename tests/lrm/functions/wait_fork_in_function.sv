// 13.4 a): a function shall not contain a wait fork.
module top;
  function void f();
    wait fork;
  endfunction

  initial $display("done");
endmodule
