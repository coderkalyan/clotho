// 13.4 a): a function shall not contain a wait, though its condition may hold.
module top;
  int x = 1;

  function void f();
    wait (x == 1);
  endfunction

  initial $display("done");
endmodule
