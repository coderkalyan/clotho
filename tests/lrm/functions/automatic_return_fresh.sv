// 13.4.2, 6.21: the implicit variable of an automatic function starts each call
// at its default value, x for a 4-state type.
module top;
  function automatic logic [7:0] f(bit set, logic [7:0] v);
    if (set) f = v;
  endfunction

  initial begin
    $display("%h", f(1'b1, 8'h07));
    $display("%h", f(1'b0, 8'h09));
  end
endmodule
