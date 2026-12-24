// Two ports cannot be given the same name explicitly, unlike an implicit port that
// is listed twice.
module top(.a(i), .a(j));
  input i, j;
endmodule
