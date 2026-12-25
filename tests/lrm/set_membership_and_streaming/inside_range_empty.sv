// 11.4.13: a range whose left bound is greater than its right bound contains no values.
module top;
  int a = 5;
  logic [3:0] unknown = 4'b00x1;
  initial begin
    $display("reversed %b", a inside {[9:1]});
    $display("reversed then value %b", a inside {[9:1], 5});
    $display("unknown value %b", unknown inside {[4'd9:4'd1]});
  end
endmodule
