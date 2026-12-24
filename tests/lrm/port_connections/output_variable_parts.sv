// 23.3.3.2, 6.5: each bit of a variable is an independent element, so two output
// ports and a procedure may each write their own bits.
module child(input [1:0] i, output [1:0] o);
  assign o = i;
endmodule

module top;
  logic [5:0] v;
  child lo(2'b11, v[1:0]);
  child mid(2'b01, v[3:2]);

  initial begin
    v[5:4] = 2'b10;
    #1 $display("%b", v);
    v[5:4] = 2'b01;
    #1 $display("%b", v);
  end
endmodule
