// The legal counterpart of missing_argument.
module top;
  logic [7:0] v = 8'h15;
  initial begin
    $display("%0d %0d", v, v);
  end
endmodule
