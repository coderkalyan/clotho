// 16.9.3: $past(e, k, g) is the value of e at the kth strictly prior tick at
// which g was true, or the default sampled value of e if there are fewer than
// k such ticks. The three calls share an operand and differ in k and g.
// 11.5, 11.8.2: the call is a simple operand of ==, so the 32-bit comparison
// extends its result and does not widen the 4-bit sum inside it.
module past_ticks_gating;
  bit clk = 0;
  logic [3:0] a = 4'd1, b = 4'd1;  // the default sampled value of a + b is 2
  bit g = 0, h = 0;

  int gated1 = -1, gated2 = -1, plain2 = -1;

  // Each cover records the one value k that $past returned.
  for (genvar k = 0; k < 16; k++) begin : value
    cover property (@(posedge clk) $past(a + b, , g && !h) == k)  gated1 = k;
    cover property (@(posedge clk) $past(a + b, 2, g && !h) == k) gated2 = k;
    cover property (@(posedge clk) $past(a + b, 2) == k)          plain2 = k;
  end

  task tick(input int n);
    #5 clk = 1;
    #5 $display("tick %0d: gated1=%0d gated2=%0d plain2=%0d", n, gated1, gated2, plain2);
    gated1 = -1;
    gated2 = -1;
    plain2 = -1;
    clk = 0;
  endtask

  initial begin
    a = 4'd2; b = 4'd1; g = 1; h = 0; tick(1);  // a + b is 3, gate open
    a = 4'd3; b = 4'd1; g = 1; h = 1; tick(2);  // 4, closed
    a = 4'd3; b = 4'd2; g = 0; h = 0; tick(3);  // 5, closed
    a = 4'd15; b = 4'd7; g = 1; h = 0; tick(4);  // 22 modulo 16 is 6, open
    a = 4'd4; b = 4'd3; g = 1; h = 1; tick(5);  // 7, closed
    a = 4'd5; b = 4'd3; g = 1; h = 0; tick(6);  // 8, open
    a = 4'd5; b = 4'd4; g = 1; h = 0; tick(7);  // 9, open
  end
endmodule
