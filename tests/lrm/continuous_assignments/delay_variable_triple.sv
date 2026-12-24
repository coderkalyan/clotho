// The single delay of an assignment to a variable may be a min:typ:max triple. Which of the
// three is used is the tool's choice.
module top;
  logic a, v;
  time t0, d;
  assign #(8:4:6) v = a;
  initial begin
    a = 1'b0;
    #20 t0 = $time;
    a = 1'b1;
    @(v) d = $time - t0;
    $display("v=%b delay is one of the three: %b", v, d == 8 || d == 4 || d == 6);
  end
endmodule
