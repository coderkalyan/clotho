// 6.8, 6.11.3: signed applies to a type without a range; its one bit is the sign.
module top;
  logic signed s;
  logic        u;
  int          i;
  initial begin
    s = 1'b1;
    u = 1'b1;
    i = s;
    $display("signed scalar %0d", i);
    i = u;
    $display("unsigned scalar %0d", i);
  end
endmodule
