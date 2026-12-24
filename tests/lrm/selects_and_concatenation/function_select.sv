// A.8.4: the value of a function call can be selected from directly.
module t;
  int i = 1;
  function automatic logic [7:0] invert(input logic [7:0] v);
    return ~v;
  endfunction
  initial $display("%h %b", invert(8'h5A)[7:4], invert(8'h5A)[i]);
endmodule
