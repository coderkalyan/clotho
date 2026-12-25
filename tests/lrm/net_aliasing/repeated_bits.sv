// The example of 10.11 in which two statements repeat only the outer bits.
module top;
  wire [15:0] bus16;
  wire [11:0] low12, high12;
  alias bus16 = {high12[11:8], low12}; alias bus16 = {high12, low12[3:0]};
endmodule
