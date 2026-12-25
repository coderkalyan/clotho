// 13.4.1, 10.8, 11.8.3: a returned value is extended by its own sign, not by that of
// the return type, so an unsigned value with its top bit set stays positive.
module top;
  function automatic int from_bits(bit [1:0] v);
    return v;
  endfunction

  function automatic int from_logic(logic [7:0] v);
    return v;
  endfunction

  initial $display("%0d %0d", from_bits(2'b11), from_logic(8'hFF));
endmodule
