// 6.21: an initializer in a static procedural block requires the static (or
// automatic) keyword.
module top;
  initial begin
    int n = 5;
    $display("done");
  end
endmodule
