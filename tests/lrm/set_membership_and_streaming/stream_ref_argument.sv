// 13.5.2, 10.8: a ref argument needs a variable, and passing one is not an assignment, so it takes no stream.
module top;
  logic [7:0] a = 8'h11;
  function automatic void clear(ref logic [7:0] x);
    x = 8'h00;
  endfunction
  initial clear({>>{a}});
endmodule
