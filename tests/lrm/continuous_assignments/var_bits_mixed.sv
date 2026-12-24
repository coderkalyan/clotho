// Different bits of a variable may be written continuously and procedurally.
module top;
  logic a;
  logic [3:0] v;
  assign v[0] = a;
  assign v[1] = ~a;
  initial begin
    v[3:2] = 2'b10;
    a = 1;
    #1 $display("v=%b", v);
    a = 0;
    #1 $display("v=%b", v);
    v[3:2] = 2'b01;
    #1 $display("v=%b", v);
  end
endmodule
