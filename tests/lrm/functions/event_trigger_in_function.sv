// 13.4.4: a function may trigger an event.
module top;
  event ev;

  function void f();
    -> ev;
  endfunction

  initial @ev $display("%0d triggered", $time);
  initial #1 f();
endmodule
