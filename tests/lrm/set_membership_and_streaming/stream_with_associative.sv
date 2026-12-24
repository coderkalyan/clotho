// 11.4.14.4, 7.4.6: with in a pack acts as a slice, and an associative array cannot be sliced.
module top;
  byte aa [int];
  byte q [$];
  initial q = {>>{aa with [0:1]}};
endmodule
