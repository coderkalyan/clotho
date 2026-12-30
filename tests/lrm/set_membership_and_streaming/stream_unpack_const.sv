// 6.20.6, 11.4.14.3: an unpack writes its operands, so a const variable cannot be one.
module top;
  const byte c = 8'h00;
  initial {>>{c}} = 8'h11;
endmodule
