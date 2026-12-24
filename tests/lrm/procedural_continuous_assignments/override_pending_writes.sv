// 4.9.4, 10.6.1, 10.6.2: whether a nonblocking write is overridden is decided when the
// variable is updated, not when the statement runs.
module top;
  logic [3:0] f0 = 4'd1;
  logic [3:0] a0 = 4'd1;
  logic [3:0] late_f = 4'd1;
  logic [3:0] late_a = 4'd1;

  initial begin
    f0 <= 4'd3;
    a0 <= 4'd3;
    force f0 = 4'd9;
    assign a0 = 4'd9;
    #1 $display("nonblocking, then force: %0d", f0);
    $display("nonblocking, then assign: %0d", a0);
    release f0;
    deassign a0;
    #1 $display("both ended: %0d %0d", f0, a0);

    force late_f = 4'd9;
    late_f <= 4'd5;
    release late_f;
    assign late_a = 4'd9;
    late_a <= 4'd5;
    deassign late_a;
    #1 $display("force ended before the update: %0d", late_f);
    $display("assign ended before the update: %0d", late_a);
  end
endmodule
