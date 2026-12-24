// 24.3: an anonymous program may refer hierarchically to a design signal; only
// references to other program scopes are excluded.
program;
  function int peek();
    return top.x;
  endfunction
endprogram

module top;
  int x = 9;
  p u();
endmodule

program p;
  initial $display("%0d", peek());
endprogram
