// An assignment to a constant select drives those bits and no others.
module top;
  logic [3:0] a;
  logic b;
  wire [7:0] w;
  logic [7:0] v;
  assign w[7:4] = a;
  assign w[0] = b;
  assign v[7:4] = a;
  assign v[0] = b;
  initial begin
    a = 4'b1010; b = 1;
    #1 $display("w=%b v=%b", w, v);
    a = 4'b0110;
    #1 $display("w=%b v=%b", w, v);
  end
endmodule
