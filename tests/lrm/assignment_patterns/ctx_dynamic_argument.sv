// 10.8, 7.7: a pattern passed to a dynamic array argument sets the size of the argument for that call.
module top;
  function automatic int size_and_last(input int d []);
    return 100 * d.size() + d[d.size() - 1];
  endfunction
  initial $display("%0d %0d", size_and_last('{4, 5, 6}), size_and_last('{7}));
endmodule
