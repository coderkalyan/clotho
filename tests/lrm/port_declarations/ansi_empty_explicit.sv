// An ANSI explicit port without an expression connects to nothing inside.
module m(input .a(), output .b(), input wire c);
  initial begin
    #1;
    $display("c %b", c);
  end
endmodule

module top;
  wire n = 1'b1;
  wire o;
  m u(.a(n), .b(o), .c(1'b0));
  initial begin
    #2;
    $display("a %b b %b", n, o);
  end
endmodule
