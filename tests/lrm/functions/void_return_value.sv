// 13.2: a void function shall not return a value.
module top;
  function void f();
    return 1;
  endfunction

  initial $display("done");
endmodule
