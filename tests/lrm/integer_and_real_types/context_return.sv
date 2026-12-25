// 10.8: a return statement converts to the return type of the function.
module top;
  function automatic int to_int(real x);
    return x;
  endfunction
  function automatic real to_real(int x);
    return x;
  endfunction
  function automatic bit [3:0] to_bits(logic [3:0] x);
    return x;
  endfunction
  function automatic logic [7:0] widen(logic signed [3:0] x);
    return x;
  endfunction
  initial begin
    $display("int %0d", to_int(2.5));
    $display("real %.2f", to_real(7) / 2);
    $display("bit %b", to_bits(4'b1x0z));
    $display("widened %b", widen(4'b1000));
  end
endmodule
