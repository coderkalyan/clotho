// Changes in several regions of one time step give one display, with the final values.
module top;
  int a, b, c;

  always @(b) c <= b + 1;

  initial begin
    $monitor("a=%0d b=%0d c=%0d", a, b, c);
    #10 a = 1;
    a = 2;
    b <= 3;
    #10 $finish;
  end
endmodule
