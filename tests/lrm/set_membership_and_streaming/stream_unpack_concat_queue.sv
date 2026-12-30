// Ruling on 11.4.14.3 with 10.10: a concatenation that holds a queue is only a source, so it is not unpacked into.
module top;
  byte a;
  byte q [$];
  initial {>>{ {a, q} }} = 24'h010203;
endmodule
