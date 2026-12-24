// 13.4 a): a function shall not contain a fork-join, though nothing in it takes
// time.
module top;
  int x;

  function void f();
    fork x = 1; join
  endfunction

  initial $display("done");
endmodule
