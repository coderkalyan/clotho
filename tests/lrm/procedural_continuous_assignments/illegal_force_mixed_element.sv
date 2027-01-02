// 6.21, 10.6.2: an element of an unpacked array is a singular variable, and m[0] has mixed
// assignments of its own.
module top;
  logic [7:0] m [2];
  assign m[0][3:0] = 4'h3;
  initial m[0][7:4] = 4'h1;
  initial force m[0] = 8'hff; // illegal
endmodule
