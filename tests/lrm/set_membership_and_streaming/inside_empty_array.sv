// 11.4.13: an array without elements adds no member to the set.
module top;
  int a = 0;
  int empty [$];
  initial begin
    $display("alone %b", a inside {empty});
    $display("with a value %b", a inside {empty, 0});
  end
endmodule
