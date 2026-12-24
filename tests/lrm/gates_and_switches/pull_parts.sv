// 28.10, 28.3.6: a pull source drives only the bits on its terminal, alone or in an array, and
// other drivers of the same vector keep their own bits.
module top;
  logic i;
  wire [3:0] v;
  wire [7:0] w;
  wire hi;
  wire [1:0] lo;
  pullup u1 (v[1]);
  pullup u2 [1:0] (w[5:4]);
  pulldown u3 (w[0]);
  buf g1 (w[4], i);
  buf g2 (w[2], i);
  pulldown u4 [1:0] ({hi, lo[0]});
  initial begin
    i = 1'b0;
    #1;
    $display("select        %b", v);
    $display("array, i=0    %b", w);
    i = 1'b1;
    #1;
    $display("array, i=1    %b", w);
    $display("concatenation %b %b", hi, lo);
  end
endmodule
