// 6.24.3, 6.24.1: a bit-stream cast of a constant is a constant, to and from an unpacked type.
module top;
  typedef byte row_t [4];
  typedef logic [31:0] vector_t;
  localparam row_t ROW = row_t'(32'h11223344);
  localparam vector_t BACK = vector_t'(ROW);
  initial begin
    $display("array %h %h %h %h", ROW[0], ROW[1], ROW[2], ROW[3]);
    $display("vector %h", BACK);
  end
endmodule
