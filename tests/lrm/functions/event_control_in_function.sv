// 13.4 a): a function shall not contain an event control.
module top;
  event ev;

  function void f();
    @ev;
  endfunction

  initial $display("done");
endmodule
