// 11.2.2, 6.22.2: unpacked arrays and slices of equivalent type can be compared;
// arrays of one size are equivalent whatever their bounds are.
module t;
  logic [3:0] a[0:2] = '{4'd1, 4'd2, 4'd3};
  logic [3:0] b[5:7] = '{4'd1, 4'd2, 4'd3};
  initial begin
    $display("equal: == %b != %b", a == b, a != b);
    b[7] = 4'd9;
    $display("last differs: == %b != %b", a == b, a != b);
    $display("equal slices: == %b != %b", a[0:1] == b[5:6], a[0:1] != b[5:6]);
  end
endmodule
