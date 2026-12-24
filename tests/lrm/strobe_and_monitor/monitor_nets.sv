// Nets can be monitored, including one named hierarchically in another instance.
module child (input logic a, output wire y);
  wire n;

  assign y = a;
  assign n = ~a;
endmodule

module top;
  logic a;
  wire y;

  child u (.a(a), .y(y));

  initial begin
    $monitor("y=%b n=%b", y, u.n);
    a = 0;
    #10 a = 1;
    #10 $finish;
  end
endmodule
