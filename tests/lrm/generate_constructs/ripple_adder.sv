// 27.4 Example 4: gates and the nets that join them are created in each instance.
module adder #(parameter SIZE = 4) (
  output co, output [SIZE-1:0] sum, input [SIZE-1:0] a, b, input ci);
  wire [SIZE:0] c;
  genvar i;
  assign c[0] = ci;
  for (i = 0; i < SIZE; i = i + 1) begin : bitnum
    wire t1, t2, t3;
    xor g1(t1, a[i], b[i]);
    xor g2(sum[i], t1, c[i]);
    and g3(t2, a[i], b[i]);
    and g4(t3, t1, c[i]);
    or g5(c[i+1], t2, t3);
  end
  assign co = c[SIZE];
endmodule

module top;
  wire co;
  wire [3:0] sum;
  adder u(co, sum, 4'd9, 4'd8, 1'b1);
  initial #1 $display("%b %b", co, sum);
endmodule
