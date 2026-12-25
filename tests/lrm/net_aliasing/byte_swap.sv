// The byte order swap of 10.11 between inout ports. Two instances in a row
// share q and join the halves of pr, swapping twice.
module byte_swap(inout wire [31:0] A, inout wire [31:0] B);
  alias {A[7:0], A[15:8], A[23:16], A[31:24]} = B;
endmodule

module top;
  wire [63:0] pr;
  wire [31:0] q;
  logic [31:0] dl, dh;
  assign pr[31:0] = dl;
  assign pr[63:32] = dh;
  byte_swap u0(pr[31:0], q);
  byte_swap u1(q, pr[63:32]);

  initial begin
    dl = 32'h11223344; dh = 'z;
    #1 $display("low driven: pr=%h q=%h", pr, q);
    dl = 'z; dh = 32'haabbccdd;
    #1 $display("high driven: pr=%h q=%h", pr, q);
    $finish;
  end
endmodule
