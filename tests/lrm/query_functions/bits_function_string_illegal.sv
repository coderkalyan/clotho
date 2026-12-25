// 20.6.2, 6.16: a function returning a string returns a dynamically sized type.
module top;
  function automatic string f();
    return "abc";
  endfunction
  initial $display("%0d", $bits(f()));
endmodule
