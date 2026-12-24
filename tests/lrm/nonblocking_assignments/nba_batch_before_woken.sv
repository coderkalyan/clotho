// 10.4.2, 4.5: all updates of one NBA batch are performed before any process they
// wake runs, whether it assigns or only reads. This is a ruling: 4.5 taken alone
// would let a process woken by the first update run before the second.
module top;
  logic a = 1'b0;
  logic b = 1'b0;
  logic y = 1'b0;

  always @(a) $display("reader b=%b", b);
  always @(a) y = b;

  initial begin
    #1;
    a <= 1'b1;
    b <= 1'b1;
    #1 $display("assigned y=%b", y);
  end
endmodule
