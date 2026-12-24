// 13.4 a): a function shall not contain a fork-join_any.
module top;
  int x;

  function void f();
    fork x = 1; join_any
  endfunction

  initial $display("done");
endmodule
