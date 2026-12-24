// 20.9, 11.2.1: the bit vector functions are constant when their arguments are.
module top;
  logic [$countones(8'b1011_0001)-1:0] v;
  localparam int C = $countbits(4'b1x0z, 'x, 'z);
  localparam bit H = $onehot(8'h10);
  localparam bit H0 = $onehot0(8'h11);
  localparam bit U = $isunknown(4'b10z0);
  initial begin
    $display("countones width %0d", $bits(v));
    $display("countbits %0d", C);
    $display("onehot %b", H);
    $display("onehot0 %b", H0);
    $display("isunknown %b", U);
  end
endmodule
