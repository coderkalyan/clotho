// The output is assigned like a string literal, which an enumeration takes only by cast.
module sformat_to_enum;
  enum logic [7:0] {A = 8'h41, B = 8'h42} e;
  initial $sformat(e, "A");
endmodule
