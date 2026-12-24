// The legal counterpart of undefined_specifier.
module top;
  logic [7:0] v = 8'h15;
  initial begin
    $display("%o", v);
  end
endmodule
