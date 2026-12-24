// 13.4 a): a function shall not contain a wait_order.
module top;
  event a, b;

  function void f();
    wait_order (a, b);
  endfunction

  initial $display("done");
endmodule
