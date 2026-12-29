// Ruling on 11.4.14.3 with A.8.5: every part of a concatenation that is unpacked into shall be a variable.
module top;
  byte a;
  initial {>>{ {a, 1'b0} }} = 9'h002;
endmodule
