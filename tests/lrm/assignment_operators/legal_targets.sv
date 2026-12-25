// A.8.5: the targets of this design are variables; the net and the constant are only read.
module top;
  wire [7:0] w;
  const int k = 5;
  int a, b, v;
  assign w = 8'd1;
  initial begin
    a = 1;
    b = 2;
    v++;
    a += 1;
    #1 $display("w=%0d k=%0d v=%0d a=%0d b=%0d", w, k, v, a, b);
  end
endmodule
