// 16.5.1, 16.9.3: the sampled value of a function call is the function applied
// to the sampled values of its arguments. Before the first tick, the function
// is applied to their default sampled values.
module past_function_call;
  bit clk = 0;
  logic [3:0] v = 4'd2;

  function automatic logic [3:0] plus3(input logic [3:0] x);
    return x + 4'd3;
  endfunction

  int past_value = -1;

  // v changes in the same time step as the clock. Its sampled value is 2 at
  // tick 1, 3 at tick 2, and so on.
  always @(posedge clk) v <= v + 4'd1;

  // The cover that matches records the value k that $past returned.
  for (genvar k = 0; k < 16; k++) begin : value
    cover property (@(posedge clk) $past(plus3(v)) == k) past_value = k;
  end

  initial
    for (int n = 1; n <= 4; n++) begin
      #5 clk = 1;
      #5 $display("tick %0d: past=%0d", n, past_value);
      past_value = -1;
      clk = 0;
    end
endmodule
