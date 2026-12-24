// 10.6.1 (ruling on packed parts): a packed array element is part of a variable.
module top;
  logic [1:0][3:0] v;
  initial begin
    assign v[1] = 4'd1;
  end
endmodule
