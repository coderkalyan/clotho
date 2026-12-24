// 16.6: a function that is not automatic shall preserve no state.
module top;
  bit clk;
  bit a;

  function bit rises(bit x);
    static bit last;
    rises = x && !last;
    last = x;
  endfunction

  cover property (@(posedge clk) rises(a));
endmodule
