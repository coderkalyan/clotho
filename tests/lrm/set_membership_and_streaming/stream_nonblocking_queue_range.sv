// Ruling on 10.4.2 with 11.4.14.4: a with range writes elements, and elements of a queue cannot be written by <=.
module top;
  byte q [$];
  initial {>>{q with [0 +: 2]}} <= 16'h0102;
endmodule
