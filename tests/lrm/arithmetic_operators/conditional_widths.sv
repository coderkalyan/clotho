// Table 11-21, 11.6.2: both branches of ?: take the larger of their sizes, the
// one not selected included; the condition is self-determined.
module test;
  logic       c = 1'b1;
  logic [3:0] a = 4'd15, b = 4'd1;
  logic [4:0] d = 5'd0;
  logic [7:0] r;
  initial begin
    $display("branch: %b", c ? (a + b) : d);
    r = (a + b) ? 8'd1 : 8'd2;
    $display("condition: %0d", r);
  end
endmodule
