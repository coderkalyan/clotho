// 20.7: type definitions are expanded before the dimensions are numbered.
module top;
  typedef bit [1:5] bsix;
  typedef bsix mem_type [0:3];
  bsix [1:10] v;
  mem_type    ba [0:7];
  initial begin
    $display("packed: count %0d", $dimensions(v));
    $display("1: %0d", $right(v, 1));
    $display("2: %0d", $right(v, 2));
    $display("unpacked: count %0d, unpacked %0d", $dimensions(ba), $unpacked_dimensions(ba));
    $display("1: %0d", $right(ba, 1));
    $display("2: %0d", $right(ba, 2));
    $display("3: %0d", $right(ba, 3));
  end
endmodule
