// Ruling on 11.4.14.3 with 11.4.12: a concatenation of variables can be an unpack operand and is written part by part.
module top;
  byte a, b;
  initial begin
    {>>{ {a, b} }} = 16'h0102;
    $display("%h %h", a, b);
  end
endmodule
