// 10.9, A.8.5: a pattern of nets can be the target of a continuous assignment.
module top;
  logic [7:0] v [2];
  wire [7:0] x, y;
  assign '{x, y} = v;
  initial begin
    v[0] = 1;
    v[1] = 2;
    #1 $display("x=%0d y=%0d", x, y);
    v[1] = 5;
    #1 $display("x=%0d y=%0d", x, y);
  end
endmodule
