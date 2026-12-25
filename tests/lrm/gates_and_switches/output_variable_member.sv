// 6.5, 10.3.2: by ruling, a gate may drive a bit of a member of an unpacked structure variable,
// although Syntax 28-1 and 4.9.6 speak only of nets. Another member is written procedurally.
module top;
  struct {
    bit [7:0] A;
    bit [7:0] B;
  } abc;
  not g1 (abc.A[0], abc.B[0]);
  initial begin
    abc.B = 8'd1;
    #1 $display("B[0]=%b A[0]=%b", abc.B[0], abc.A[0]);
    abc.B = 8'd0;
    #1 $display("B[0]=%b A[0]=%b", abc.B[0], abc.A[0]);
  end
endmodule
