// A variable driven by a primitive output shall not have a procedural
// assignment, and a procedural assign counts as one.
module top;
  logic a, b, y;
  buf #5 g(y, a);
  initial begin
    a = 0;
    b = 1;
    #10;
    assign y = b;
    #10 $finish;
  end
endmodule
