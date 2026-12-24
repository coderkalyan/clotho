// 9.4.2: v[i] changes value when i selects a bit that differs, and is not
// changed by a bit that i does not select.
module top;
  logic [3:0] v = 4'b0110;
  int i = 1;

  always @(v[i]) $display("change at %0d", $time);

  initial begin
    #1 i = 2;     // v[2] equals v[1]
    #1 i = 3;     // 1 to 0
    #1 v[1] = 0;  // no longer selected
    #1 v[3] = 1;  // 0 to 1
  end
endmodule
