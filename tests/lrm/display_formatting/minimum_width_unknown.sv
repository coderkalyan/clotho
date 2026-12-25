// With a field width of 0 only zeros are dropped: a digit that is x or z is
// not a leading zero.
module top;
  logic [11:0] h = 12'h0x5;
  logic [5:0]  b = 6'b00z010;
  initial begin
    $display("hex :%0h:", h);
    $display("binary :%0b:", b);
    $display("all x :%0h:", 12'hxxx);
    $display("two x :%0h:", 12'h0xx);
  end
endmodule
