// A port with a direction, a kind or a sign but no range or type is one bit of
// logic, not the type of the port before it.
module m(input signed [7:0] a, output b,
         input wire integer c, wire d,
         input [7:0] e, var f,
         input [7:0] g, signed h);
  initial begin
    #1;
    $display("direction only %0d", $bits(b));
    $display("net kind only  %0d", $bits(d));
    $display("var only       %0d", $bits(f));
    $display("sign only      %0d, negative %b", $bits(h), h < 0);
  end
endmodule

module top;
  m u(.a(8'h00), .b(), .c(32'h0), .d(1'b0), .e(8'h00), .f(1'b0), .g(8'h00), .h(1'b1));
endmodule
