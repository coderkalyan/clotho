// 20.5, 11.2.1: the shortreal conversions are allowed in constant expressions.
module top;
  localparam logic [31:0] P = $shortrealtobits(1.5);
  localparam shortreal S = $bitstoshortreal(32'h40200000);
  initial begin
    $display("bits %h", P);
    $display("value %0.3f", S);
  end
endmodule
