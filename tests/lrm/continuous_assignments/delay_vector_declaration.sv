// Rise and fall delays in a vector net's declaration are not applied bit by bit when the
// declaration has an assignment.
module top;
  logic [3:0] a;
  logic watch;
  time t0;
  wire [3:0] #(7, 3) w = a;
  always @(w) if (watch) $display("to %b after %0d", w, $time - t0);
  initial begin
    watch = 0;
    a = 4'b0011;
    #50 watch = 1;
    t0 = $time;
    a = 4'b0101;
    #20 t0 = $time;
    a = 4'b0000;
  end
endmodule
