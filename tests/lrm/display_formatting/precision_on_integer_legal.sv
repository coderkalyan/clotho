// The legal counterpart of precision_on_integer.
module top;
  logic [7:0] v = 8'h15;
  initial begin
    $display("%5d", v);
  end
endmodule
