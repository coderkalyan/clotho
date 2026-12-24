// 6.5: members, array elements and bits are independent: some may be assigned continuously
// and others procedurally. A constant index keeps the elements of an array apart.
module top;
  localparam int P = 1;
  struct {
    bit [7:0] A;
    bit [7:0] B;
    byte C;
  } abc;
  logic m [2];
  logic [3:0] v;
  assign abc.C = 8'h5a;
  assign abc.A[0] = 1'b1;
  assign abc.A[7:1] = 7'h10;
  initial abc.B = 8'h3c;
  assign m[0] = 1'b1;
  initial m[P] = 1'b0;
  assign v[3:2] = 2'b10;
  initial v[1:0] = 2'b01;
  initial begin
    #1;
    $display("%h %h %h", abc.A, abc.B, abc.C);
    $display("%b %b", m[0], m[1]);
    $display("%b", v);
  end
endmodule
