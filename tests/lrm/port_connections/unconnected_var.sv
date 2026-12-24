// 23.3.3.2: an unconnected input variable carries the default initial value of
// its data type (Table 6-7), not z.
module child(input var logic [3:0] a, input var bit [3:0] b,
             input var int i, input var real r);
endmodule

module top;
  child c(.a(), .b(), .i(), .r());

  initial begin
    #1 $display("logic %b", c.a);
    $display("bit %b", c.b);
    $display("int %0d", c.i);
    $display("real %0.1f", c.r);
  end
endmodule
